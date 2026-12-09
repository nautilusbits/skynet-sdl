// Port of SkyNet.Game/Net/DmServer.cs.

#include "net/dm_server.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <stdexcept>
#include <tuple>
#include <utility>

#include "gameplay/campaign/pickup_table.h"
#include "gameplay/campaign/soldier.h"
#include "net/dm_avatar_table.h"
#include "net/dm_item_layout.h"
#include "gameplay/player/player_controller.h"
#include "gameplay/vehicles/hull.h"
#include "gameplay/vehicles/vehicle_controller.h"
#include "gameplay/weapons/weapon_data.h"

namespace skynet::net {

using retroeng::Vec3;

namespace {

constexpr float tau = 6.283185307179586f;

bool equal_ignore_case(std::string_view a, std::string_view b) {
    if (a.size() != b.size()) {
        return false;
    }
    for (std::size_t i = 0; i < a.size(); ++i) {
        const auto fold = [](char c) {
            return static_cast<char>(
                c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c);
        };
        if (fold(a[i]) != fold(b[i])) {
            return false;
        }
    }
    return true;
}

float hyp(float a, float b) { return std::sqrt(a * a + b * b); }

}  // namespace

const std::array<const char*, 12>& DmServer::bot_names() {
    static const std::array<const char*, 12> names{
        "T-800", "T-600", "HK-UNIT", "SKYNET", "CYBERDYNE", "ENDO",
        "T-1000", "SERIES 800", "DYSON", "REESE", "CONNOR", "MARCUS"};
    return names;
}

const float DmServer::vehicle_yaw_step = 0x80 / 2048.0f * tau;

DmServer::DmServer(DmSettings settings, std::uint32_t seed)
    : settings_(std::move(settings)), rng_(seed) {
    time_left_ = settings_.round_seconds();
}

bool DmServer::is_alive(int id) const {
    const auto found = players_.find(id);
    return found != players_.end() && found->second.alive;
}

float DmServer::max_health_of(int id) const {
    return players_.find(id) != players_.end() ? DmProtocol::dos_health
                                               : campaign::Soldier::max_health;
}

int DmServer::humans() const {
    int count = 0;
    for (const auto& entry : players_) {
        count += entry.second.bot ? 0 : 1;
    }
    return count;
}

int DmServer::bot_count() const {
    int count = 0;
    for (const auto& entry : players_) {
        count += entry.second.bot ? 1 : 0;
    }
    return count;
}

// ---- roster ----

DmPlayer* DmServer::add_human(int id, std::string_view name, DmClass cls,
                              int avatar) {
    if (id <= 0 || players_.find(id) != players_.end()) {
        return nullptr;
    }

    const int cap = settings_.max_players > 0
                        ? std::min(settings_.max_players, DmProtocol::max_peers)
                        : DmProtocol::max_peers;
    if (humans() >= cap) {
        return nullptr;
    }

    return add(id,
               unique_name(DmProtocol::clean_text(name,
                                                  DmProtocol::max_name_length),
                           "PLAYER"),
               cls, false, avatar);
}

DmPlayer* DmServer::add_bot(std::optional<DmClass> cls) {
    const int id = first_bot_id - bot_seq_;
    ++bot_seq_;
    std::string name =
        bot_names()[static_cast<std::size_t>((first_bot_id - id) %
                                             static_cast<int>(bot_names().size()))];
    if (name_taken(name)) {
        name += "-" + std::to_string(first_bot_id - id + 1);
    }

    const DmClass chosen =
        cls ? *cls
            : static_cast<DmClass>(next_int(2));
    const std::vector<int>& looks = DmAvatarTable::of_class(chosen);
    DmPlayer* player = add(id, name, chosen, true,
                           looks[static_cast<std::size_t>(
                               next_int(static_cast<int>(looks.size())))]);
    if (!spawns_.empty()) {
        respawn(id);
    }
    return player;
}

void DmServer::remove_player(int id) {
    if (players_.erase(id) == 0) {
        return;
    }

    respawn_at_.erase(id);
    died_at_.erase(id);
    driver_gone(id);
    level_ready_.erase(id);
    pending_class_.erase(id);
    buckets_.erase(id);
    travel_.erase(id);
    if (player_removed) {
        player_removed(id);
    }
}

DmPlayer* DmServer::add(int id, std::string name, DmClass cls, bool bot,
                        int avatar) {
    DmPlayer player;
    player.id = id;
    player.name = std::move(name);
    player.cls = cls;
    player.avatar = DmAvatarTable::resolve(avatar, cls);
    player.bot = bot;
    player.health = DmProtocol::dos_health;
    DmPlayer& placed = players_[id] = std::move(player);
    if (player_added) {
        player_added(placed);
    }
    return &placed;
}

std::string DmServer::unique_name(const std::string& name,
                                  const std::string& fallback) const {
    const std::string base = name.empty() ? fallback : name;
    std::string candidate = base;
    for (int i = 2; name_taken(candidate); ++i) {
        candidate = base + std::to_string(i);
    }
    return candidate;
}

bool DmServer::name_taken(std::string_view name) const {
    for (const auto& entry : players_) {
        if (equal_ignore_case(entry.second.name, name)) {
            return true;
        }
    }
    return false;
}

// ---- the arena ----

void DmServer::set_arena(const DmArena& arena) {
    spawns_ = arena.spawns;
    place_vehicles(arena.jeep_spots, arena.hk_spots);
    pickups_.clear();
    pickup_respawn_at_.clear();
    next_pickup_key_ = 1;
    for (const auto& placed :
         DmItemLayout::lay(static_cast<int>(arena.item_spots.size()),
                           [this](const std::string& category) {
                               const auto found = settings_.items.find(category);
                               return found != settings_.items.end()
                                          ? found->second
                                          : 0;
                           })) {
        const int key = next_pickup_key_++;
        DmPickup pickup;
        pickup.key = key;
        pickup.sprite = placed.second;
        pickup.position =
            arena.item_spots[static_cast<std::size_t>(placed.first)];
        pickups_[key] = pickup;
    }
}

void DmServer::level_ready(int id) {
    if (players_.find(id) != players_.end() && level_ready_.insert(id).second) {
        respawn(id);
    }
}

// ---- poses ----

int DmServer::pose(int id, const Vec3& pos, float yaw, float pitch, int flags,
                   float car_yaw) {
    const auto found = players_.find(id);
    if (found == players_.end()) {
        return flags;
    }

    DmPlayer& player = found->second;
    player.position = pos;
    player.yaw = yaw;
    player.pitch = pitch;
    if (DmVehicle* vehicle = vehicle_of(id)) {
        // DOS has no vehicle pose: the record follows its driver (0x390C7).
        // The heading comes with the pose (the jeep's turret is the view, the
        // car turns on its own).
        vehicle->position = pos;
        vehicle->yaw = std::isfinite(car_yaw) ? car_yaw : yaw;
    }

    return server_flags(id, flags);
}

int DmServer::server_flags(int id, int flags) {
    // The scanner only in a HUMAN's hand, on foot (a machine has none,
    // 0x134a9c).
    const auto found = players_.find(id);
    const bool human = found != players_.end() &&
                       found->second.cls == DmClass::Human;
    const int weapon = DmProtocol::weapon_of(flags);
    flags &= DmProtocol::flag_moving | DmProtocol::flag_firing |
             (human ? DmProtocol::flag_scanner : 0);

    // The weapon in hand rides along and stays on the roster (DOS's player
    // byte +0x20).
    if (found != players_.end() && weapon >= 0) {
        found->second.weapon = weapon;
        flags |= DmProtocol::weapon_bits(weapon);
    }

    if (const DmVehicle* vehicle = vehicle_of(id)) {
        flags &= ~DmProtocol::flag_scanner;
        flags |= static_cast<int>(vehicle->kind) << DmProtocol::vehicle_shift;
    }

    return is_alive(id) ? flags : flags | DmProtocol::flag_dead;
}

bool DmServer::client_pose(int id, const Vec3& pos, float yaw, float pitch,
                           int flags, float car_yaw) {
    Vec3 accepted;
    return client_pose(id, pos, yaw, pitch, flags, car_yaw, accepted);
}

bool DmServer::client_pose(int id, const Vec3& pos, float yaw, float pitch,
                           int flags, float car_yaw, Vec3& accepted) {
    accepted = pos;
    if (!gate(id, DmProtocol::Limit::Pose) || !DmProtocol::sane_pos(pos) ||
        !std::isfinite(yaw) || !std::isfinite(pitch)) {
        return false;
    }

    const std::optional<Vec3> place = travel(id, pos);
    if (!place) {
        return false;
    }

    accepted = *place;
    pose(id, *place, yaw, pitch, flags, car_yaw);
    return true;
}

float DmServer::speed_of(int id) const {
    const auto found = players_.find(id);
    return DmProtocol::speed_factor(
        found != players_.end() ? found->second.cls : DmClass::Human,
        settings_.classes);
}

float DmServer::top_speed(int id) const {
    const DmVehicle* vehicle = vehicle_of(id);
    if (vehicle != nullptr && vehicle->kind == missions::VehicleMode::Jeep) {
        return vehicles::VehicleController::jeep_max_speed;
    }
    if (vehicle != nullptr && vehicle->kind == missions::VehicleMode::Hk) {
        return hyp(vehicles::VehicleController::hk_speed,
                   vehicles::VehicleController::hk_strafe_run);
    }
    return hyp(player::PlayerController::run_speed,
               player::PlayerController::strafe_run_speed) *
           speed_of(id);
}

// ---- the travel guard ----

std::optional<Vec3> DmServer::travel(int id, const Vec3& pos) {
    DmPlayer& player = players_.at(id);
    if (!limit_travel) {
        return pos;
    }

    TravelGuard& guard = travel_of(id);
    const double rate = static_cast<double>(top_speed(id)) * travel_slack;
    guard.budget =
        std::min(guard.budget + (now_ - guard.at) * rate,
                 static_cast<double>(rate * travel_burst + travel_margin));
    guard.down =
        std::min(guard.down + (now_ - guard.at) * fall_rate,
                 static_cast<double>(fall_rate * travel_burst + travel_margin));
    guard.at = now_;
    if (!player.alive) {
        return player.position;  // the body lies where it fell
    }

    const Vec3 d = pos - player.position;
    const float across = std::sqrt(d.x * d.x + d.z * d.z) + std::max(0.0f, d.y);
    const float down = std::max(0.0f, -d.y);
    if (across <= guard.budget && down <= guard.down) {
        guard.budget -= across;
        guard.down -= down;
        return pos;
    }

    if (now_ < guard.fresh_until) {
        ++poses_dropped_;
        return std::nullopt;
    }

    const double f =
        std::min(across > 0.0f ? guard.budget / across : 1.0,
                 down > 0.0f ? guard.down / down : 1.0);
    const float clamped = static_cast<float>(std::clamp(f, 0.0, 1.0));
    const Vec3 place = player.position + d * clamped;
    guard.budget = std::max(0.0, guard.budget - across * clamped);
    guard.down = std::max(0.0, guard.down - down * clamped);
    ++poses_clamped_;
    if (now_ - guard.logged_at >= 1.0) {
        guard.logged_at = now_;
        if (warned) {
            char line[256];
            std::snprintf(line, sizeof(line),
                          "%s's pose moved %.0f units at once (top speed "
                          "%.0f/s): clamped to %.0f",
                          player.name.c_str(),
                          static_cast<double>(d.length()),
                          static_cast<double>(top_speed(id)),
                          static_cast<double>((place - player.position)
                                                  .length()));
            warned(line);
        }
    }

    return place;
}

DmServer::TravelGuard& DmServer::travel_of(int id) {
    auto found = travel_.find(id);
    if (found == travel_.end()) {
        TravelGuard guard;
        guard.at = now_;
        found = travel_.emplace(id, guard).first;
    }
    return found->second;
}

void DmServer::teleported(int id) {
    TravelGuard& guard = travel_of(id);
    guard.at = now_;
    guard.budget = travel_margin;
    guard.down = travel_margin;
    guard.fresh_until = now_ + respawn_fresh;
}

bool DmServer::client_fire(int id, int weapon, const Vec3& from,
                           const Vec3& dir) {
    if (!gate(id, DmProtocol::Limit::Fire) || !DmProtocol::sane_pos(from) ||
        !std::isfinite(dir.x) || !std::isfinite(dir.y) ||
        !std::isfinite(dir.z) || dir.length_squared() < 0.01f) {
        return false;
    }

    // Bots hear the shot where it left and weigh the shooter's weapon: both
    // must be real.
    if (!fireable(id, weapon) ||
        (limit_travel &&
         (from - players_.at(id).position).length() > fire_reach(id))) {
        return false;
    }

    players_.at(id).weapon = weapon;
    return true;
}

float DmServer::fire_reach(int id) const {
    return top_speed(id) * travel_burst + travel_margin + fire_slack;
}

bool DmServer::fireable(int id, int weapon) const {
    if (weapon >= 0 && weapon < weapons::WeaponTable::first_vehicle) {
        return true;
    }

    const DmVehicle* vehicle = vehicle_of(id);
    if (vehicle == nullptr) {
        return false;
    }

    switch (vehicle->kind) {
        case missions::VehicleMode::Jeep:
            return weapon == vehicle_jeep_gun || weapon == vehicle_jeep_pod;
        case missions::VehicleMode::Hk:
            return weapon >= vehicle_hk_first && weapon <= vehicle_hk_last;
        default:
            return false;
    }
}

// ---- damage ----

bool DmServer::client_hit(int id, int victim, float damage, int weapon) {
    const auto found = players_.find(victim);
    if (!gate(id, victim == id ? DmProtocol::Limit::SelfHit
                              : DmProtocol::Limit::Hit) ||
        found == players_.end() || !std::isfinite(damage) || damage <= 0.0f) {
        return false;
    }

    if (!is_alive(id) && !in_shot_grace(id)) {
        return false;
    }

    damage = std::min(damage, DmProtocol::max_hit_damage);
    if (victim != id) {
        if ((players_.at(id).position - found->second.position).length() >
            DmProtocol::max_hit_range) {
            return false;
        }

        if (!bucket(id, DmProtocol::Limit::Damage)
                 .take(now_,
                       static_cast<double>(std::min(damage,
                                                    max_health_of(victim))))) {
            return false;
        }
    }

    return hit(victim, damage, id, weapon);
}

bool DmServer::in_shot_grace(int id) const {
    const auto found = died_at_.find(id);
    const double at = found != died_at_.end()
                          ? found->second
                          : -std::numeric_limits<double>::infinity();
    return now_ - at <= DmProtocol::dead_shot_grace;
}

bool DmServer::hit(int victim, float damage, int attacker, int weapon) {
    const auto found = players_.find(victim);
    if (!match_running_ || found == players_.end() || !found->second.alive ||
        !std::isfinite(damage) || damage <= 0.0f) {
        return false;
    }
    DmPlayer& player = found->second;

    // DOS scores on the victim's machine (FUN_00121313): a hit that does not
    // kill is worth scoring_hit to the attacker, the killing blow
    // scoring_kill and a kill instead (no hit).
    DmPlayer* scorer = nullptr;
    if (attacker != victim) {
        const auto found_attacker = players_.find(attacker);
        if (found_attacker != players_.end()) {
            scorer = &found_attacker->second;
        }
    }
    if (hurt) {
        hurt(victim, attacker);
    }

    // In a vehicle the hull takes the whole hit and the driver nothing (DOS
    // 0x122b52 hands it to 0x13114a, no armour); a wreck throws the driver
    // out alive.
    if (DmVehicle* ride = vehicle_of(victim)) {
        wear_hull(*ride, damage);
        score(scorer, settings_.scoring_hit);
        return true;
    }

    apply_damage(player, damage);
    if (health_changed) {
        health_changed(victim, attacker);
    }
    if (player.health <= 0.0f) {
        kill(victim, attacker, weapon);
    } else {
        score(scorer, settings_.scoring_hit);
    }

    return true;
}

void DmServer::score(DmPlayer* player, int points) {
    if (player != nullptr) {
        player->points += points;
        check_goal();
    }
}

void DmServer::apply_damage(DmPlayer& player, float points) {
    player.armour =
        std::max(0.0f, player.armour - campaign::Soldier::armour_wear * points);
    player.health = std::max(0.0f, player.health - (1.0f - player.armour) *
                                                     points);
}

void DmServer::kill(int victim, int killer, int weapon) {
    DmPlayer& player = players_.at(victim);
    player.alive = false;
    player.health = 0.0f;
    // FUN_00122b52: every death is one more and costs scoring_death, whoever
    // caused it.
    ++player.deaths;
    player.points -= settings_.scoring_death;
    died_at_[victim] = now_;
    driver_gone(victim);
    // Only yourself, the world (0) or someone already gone make it a suicide:
    // no kill for anybody and nothing more lost (DOS's killer 0). Bots are
    // negative ids, real killers.
    if (killer != victim && killer != 0) {
        const auto found = players_.find(killer);
        if (found != players_.end()) {
            ++found->second.frags;
            found->second.points += settings_.scoring_kill;
        }
    }

    respawn_at_[victim] = now_ + DmProtocol::respawn_delay;
    if (died) {
        died(victim, killer, weapon);
    }
    check_goal();
}

void DmServer::check_goal() {
    const int limit = settings_.goal_limit;
    if (!match_running_ || limit <= 0 || settings_.goal == DmGoal::Time ||
        players_.empty()) {
        return;
    }

    const DmPlayer* lead = rank(players_, settings_.goal).front();
    switch (settings_.goal) {
        case DmGoal::Points:
            if (lead->points >= limit) {
                end_match(lead->name + " REACHED " + std::to_string(limit) +
                          " POINTS");
            }
            break;
        case DmGoal::Kills:
            if (lead->frags >= limit) {
                end_match(lead->name + " REACHED " + std::to_string(limit) +
                          " KILLS");
            }
            break;
        case DmGoal::Lives: {
            const DmPlayer* worst = nullptr;
            for (const auto& entry : players_) {
                if (worst == nullptr || entry.second.deaths > worst->deaths) {
                    worst = &entry.second;
                }
            }
            if (worst != nullptr && worst->deaths >= limit) {
                end_match(worst->name + " LOST " + std::to_string(limit) +
                          " LIVES");
            }
            break;
        }
        case DmGoal::Time:
            break;
    }
}

// ---- respawn ----

void DmServer::respawn(int id) {
    const auto found = players_.find(id);
    if (found == players_.end() || !match_running_) {
        return;
    }
    DmPlayer& player = found->second;

    respawn_at_.erase(id);
    const auto pending = pending_class_.find(id);
    if (pending != pending_class_.end()) {
        const std::pair<DmClass, int> next = pending->second;
        pending_class_.erase(pending);
        if (next.first != player.cls || next.second != player.avatar) {
            player.cls = next.first;
            player.avatar = next.second;
            if (class_changed) {
                class_changed(id, next.first);
            }
        }
    }

    const DmSpawn spawn = pick_spawn();
    player.health = DmProtocol::dos_health;
    player.armour = 0.0f;
    player.alive = true;
    player.position = spawn.feet;
    player.yaw = spawn.yaw;
    teleported(id);
    if (respawned) {
        respawned(id, spawn);
    }
}

DmSpawn DmServer::pick_spawn() {
    if (spawns_.empty()) {
        return DmSpawn{Vec3{32768.0f, 800.0f, -32768.0f}, 0.0f};
    }

    DmSpawn best = spawns_[static_cast<std::size_t>(
        next_int(static_cast<int>(spawns_.size())))];
    double best_d = -1.0;
    for (const DmSpawn& spawn : spawns_) {
        double d = 1e12;
        for (const auto& entry : players_) {
            if (entry.second.alive) {
                d = std::min(
                    d, static_cast<double>(
                           (entry.second.position - spawn.feet).length()));
            }
        }

        d += next_double() * 300.0;
        if (d > best_d) {
            best_d = d;
            best = spawn;
        }
    }

    return best;
}

bool DmServer::client_set_class(int id, DmClass cls, int avatar) {
    if (!gate(id, DmProtocol::Limit::Class) ||
        static_cast<std::uint8_t>(cls) > 1) {
        return false;
    }

    const auto found = players_.find(id);
    const int own = found != players_.end() ? found->second.avatar : 0;
    const int resolved =
        DmAvatarTable::resolve(DmAvatarTable::resolve(avatar, cls) == avatar
                                   ? avatar
                                   : own,
                               cls);
    pending_class_[id] = std::pair<DmClass, int>{cls, resolved};
    return true;
}

// ---- pickups ----

bool DmServer::client_pickup(int id, int key) {
    const auto found = pickups_.find(key);
    if (!gate(id, DmProtocol::Limit::Pickup) || found == pickups_.end()) {
        return false;
    }

    return (players_.at(id).position - found->second.position).length() <=
               DmProtocol::pickup_reach &&
           pickup(key, id);
}

bool DmServer::pickup(int key, int by) {
    const auto found = pickups_.find(key);
    const auto taker = players_.find(by);
    if (found == pickups_.end() || found->second.taken ||
        taker == players_.end() || !taker->second.alive) {
        return false;
    }
    DmPickup& item = found->second;
    DmPlayer& player = taker->second;

    item.taken = true;
    const auto items = campaign::PickupTable::items();
    const auto effect = items->find(item.sprite);
    if (effect != items->end() &&
        (effect->second.heal_percent > 0 || effect->second.armour > 0)) {
        const float max = DmProtocol::dos_health;
        if (effect->second.heal_percent > 0) {
            player.health =
                std::min(max, player.health +
                                  max *
                                      static_cast<float>(
                                          effect->second.heal_percent) /
                                      100.0f);
        }

        if (effect->second.armour > 0) {
            player.armour = std::clamp(
                player.armour +
                    static_cast<float>(effect->second.armour) / 65536.0f,
                0.0f, 1.0f);
        }

        if (health_changed) {
            health_changed(by, 0);
        }
    }

    if (settings_.replenish && !item.drop) {
        pickup_respawn_at_[key] = now_ + DmProtocol::pickup_respawn;
    }

    if (pickup_taken) {
        pickup_taken(key, by);
    }
    return true;
}

DmPickup* DmServer::drop(int sprite, const Vec3& pos) {
    if (campaign::PickupTable::items()->find(sprite) ==
            campaign::PickupTable::items()->end() ||
        !DmProtocol::sane_pos(pos)) {
        return nullptr;
    }

    DmPickup item;
    item.key = next_pickup_key_++;
    item.sprite = sprite;
    item.position = pos;
    item.drop = true;
    DmPickup& placed = pickups_[item.key] = item;
    if (pickup_added) {
        pickup_added(placed);
    }
    return &placed;
}

// ---- vehicles (step 9) ----

void DmServer::place_vehicles(const std::vector<Vec3>& jeep_spots,
                              const std::vector<Vec3>& hk_spots) {
    vehicles_.clear();
    int key = 1;
    const auto place = [this, &key](const std::vector<Vec3>& spots, int count,
                                    missions::VehicleMode kind) {
        for (int i = 0; i < std::min(count, static_cast<int>(spots.size()));
             ++i) {
            const float yaw =
                wrap_angle(static_cast<float>(key - 1) * vehicle_yaw_step);
            DmVehicle vehicle;
            vehicle.key = key;
            vehicle.kind = kind;
            vehicle.home = spots[static_cast<std::size_t>(i)];
            vehicle.home_yaw = yaw;
            park(vehicle, vehicle.home, yaw, true);
            vehicles_[key++] = vehicle;
        }
    };

    const auto jeeps = settings_.items.find("jeeps");
    const auto hks = settings_.items.find("hks");
    place(jeep_spots, jeeps != settings_.items.end() ? jeeps->second : 0,
          missions::VehicleMode::Jeep);
    place(hk_spots, hks != settings_.items.end() ? hks->second : 0,
          missions::VehicleMode::Hk);
}

DmVehicle* DmServer::vehicle_of(int id) {
    return const_cast<DmVehicle*>(
        static_cast<const DmServer*>(this)->vehicle_of(id));
}

const DmVehicle* DmServer::vehicle_of(int id) const {
    if (id == 0) {
        return nullptr;
    }

    for (const auto& entry : vehicles_) {
        if (entry.second.driver == id) {
            return &entry.second;
        }
    }
    return nullptr;
}

bool DmServer::client_enter_vehicle(int id, int key) {
    const auto found = vehicles_.find(key);
    return gate(id, DmProtocol::Limit::Vehicle) && found != vehicles_.end() &&
           (players_.at(id).position - found->second.position).length() <=
               DmProtocol::vehicle_reach &&
           enter_vehicle(id, key);
}

bool DmServer::enter_vehicle(int id, int key) {
    const auto found = vehicles_.find(key);
    if (!match_running_ || !is_alive(id) || vehicle_of(id) != nullptr ||
        found == vehicles_.end() || found->second.driver != 0 ||
        found->second.wrecked) {
        return false;
    }

    DmVehicle& vehicle = found->second;
    vehicle.driver = id;
    players_.at(id).position = vehicle.position;
    if (vehicle_changed) {
        vehicle_changed(vehicle, DmVehicleEvent::Changed);
    }
    return true;
}

bool DmServer::client_leave_vehicle(int id, const Vec3& pos, float yaw) {
    if (!gate(id, DmProtocol::Limit::Vehicle)) {
        return false;
    }

    const Vec3 known = players_.at(id).position;
    Vec3 place = pos;
    if (!DmProtocol::sane_pos(place) ||
        (place - known).length() > DmProtocol::vehicle_reach) {
        place = known;
    }

    return leave_vehicle(id, place, std::isfinite(yaw) ? yaw : 0.0f);
}

bool DmServer::leave_vehicle(int id, const Vec3& pos, float yaw) {
    DmVehicle* vehicle = vehicle_of(id);
    if (vehicle == nullptr) {
        return false;
    }

    park(*vehicle, pos, yaw, false);
    if (vehicle_changed) {
        vehicle_changed(*vehicle, DmVehicleEvent::Changed);
    }
    return true;
}

void DmServer::wear_hull(DmVehicle& vehicle, float damage) {
    vehicle.hull = std::max(0.0f, vehicle.hull - damage);
    if (vehicle.hull <= 0.0f) {
        vehicle.wrecked = true;
        vehicle.driver = 0;
    }

    if (vehicle_changed) {
        vehicle_changed(vehicle, vehicle.wrecked ? DmVehicleEvent::Wrecked
                                                 : DmVehicleEvent::Changed);
    }
}

void DmServer::driver_gone(int id) {
    if (DmVehicle* vehicle = vehicle_of(id)) {
        vehicle->driver = 0;
        if (vehicle_changed) {
            vehicle_changed(*vehicle, DmVehicleEvent::Changed);
        }
    }
}

void DmServer::park(DmVehicle& vehicle, const Vec3& at, float yaw,
                    bool whole) {
    vehicle.driver = 0;
    vehicle.position = at;
    vehicle.yaw = yaw;
    if (whole) {
        vehicle.hull = vehicles::Hull::points_for(vehicle.kind);
        vehicle.wrecked = false;
    }
}

float DmServer::wrap_angle(float a) {
    a = std::fmod(a, tau);
    return a > 3.14159265358979323846f ? a - tau : a;
}

// ---- chat ----

std::optional<std::string> DmServer::client_chat(int id, std::string_view text) {
    if (!gate(id, DmProtocol::Limit::Chat)) {
        return std::nullopt;
    }

    std::string cleaned =
        DmProtocol::clean_text(text, DmProtocol::max_chat_length);
    return cleaned.empty() ? std::nullopt
                           : std::optional<std::string>(std::move(cleaned));
}

// ---- the round ----

void DmServer::end_match(std::string_view reason) {
    if (!match_running_) {
        return;
    }

    match_running_ = false;
    if (match_over) {
        match_over(std::string(reason));
    }
}

void DmServer::restart() {
    for (auto& entry : players_) {
        DmPlayer& player = entry.second;
        player.frags = 0;
        player.deaths = 0;
        player.points = 0;
        player.alive = false;
    }

    time_left_ = settings_.round_seconds();
    time_sent_ = -1;
    match_running_ = true;
    due_.clear();
    for (const auto& entry : pickups_) {
        if (entry.second.drop) {
            due_.push_back(entry.first);
        }
    }
    for (int key : due_) {
        pickups_.erase(key);
    }

    for (auto& entry : pickups_) {
        entry.second.taken = false;
    }

    pickup_respawn_at_.clear();
    respawn_at_.clear();
    if (restarted) {
        restarted();
    }
    for (auto& entry : vehicles_) {
        DmVehicle& vehicle = entry.second;
        park(vehicle, vehicle.home, vehicle.home_yaw, true);
        if (vehicle_changed) {
            vehicle_changed(vehicle, DmVehicleEvent::Returned);
        }
    }

    due_.clear();
    for (const auto& entry : players_) {
        due_.push_back(entry.first);
    }
    for (int id : due_) {
        respawn(id);
    }
}

void DmServer::update(double dt) {
    now_ += dt;
    if (!respawn_at_.empty()) {
        due_.clear();
        for (const auto& entry : respawn_at_) {
            if (now_ >= entry.second) {
                due_.push_back(entry.first);
            }
        }
        for (int id : due_) {
            respawn(id);
        }
    }

    if (!pickup_respawn_at_.empty()) {
        due_.clear();
        for (const auto& entry : pickup_respawn_at_) {
            if (now_ >= entry.second) {
                due_.push_back(entry.first);
            }
        }
        for (int key : due_) {
            pickup_respawn_at_.erase(key);
            const auto found = pickups_.find(key);
            if (found != pickups_.end()) {
                found->second.taken = false;
                if (pickup_spawned) {
                    pickup_spawned(key);
                }
            }
        }
    }

    if (match_running_ && settings_.round_seconds() > 0.0) {
        time_left_ = std::max(time_left_ - dt, 0.0);
        const int sec = static_cast<int>(std::ceil(time_left_));
        if (sec != time_sent_) {
            time_sent_ = sec;
            if (time_changed) {
                time_changed(sec);
            }
        }

        if (time_left_ <= 0.0) {
            end_match("TIME LIMIT REACHED");
        }
    }
}

std::vector<const DmPlayer*> DmServer::scoreboard() const {
    return rank(players_, settings_.goal);
}

std::vector<const DmPlayer*> DmServer::rank(
    const std::map<int, DmPlayer>& players, DmGoal goal) {
    std::vector<const DmPlayer*> order;
    order.reserve(players.size());
    for (const auto& entry : players) {
        order.push_back(&entry.second);
    }

    // Each goal's three keys best first (negated where more is better),
    // then the name, then the id.
    const auto leading = [goal](const DmPlayer& p) {
        switch (goal) {
            case DmGoal::Kills:
                return std::tuple{-p.frags, p.deaths, -p.points};
            case DmGoal::Lives:
                return std::tuple{p.deaths, -p.frags, -p.points};
            case DmGoal::Points:
            case DmGoal::Time:
            default:
                return std::tuple{-p.points, -p.frags, p.deaths};
        }
    };

    std::stable_sort(order.begin(), order.end(),
                     [&leading](const DmPlayer* a, const DmPlayer* b) {
                         const auto ka = leading(*a);
                         const auto kb = leading(*b);
                         if (ka != kb) {
                             return ka < kb;
                         }
                         if (a->name != b->name) {
                             return a->name < b->name;
                         }
                         return a->id < b->id;
                     });
    return order;
}

// ---- input budgets ----

bool DmServer::gate(int id, DmProtocol::Limit kind) {
    return players_.find(id) != players_.end() && bucket(id, kind).take(now_);
}

retroeng::net::TokenBucket& DmServer::bucket(int id, DmProtocol::Limit kind) {
    auto found = buckets_.find(id);
    if (found == buckets_.end()) {
        found = buckets_.emplace(id, std::vector<retroeng::net::TokenBucket>())
                    .first;
        found->second.reserve(DmProtocol::limits().size());
        for (const DmProtocol::RateLimit& limit : DmProtocol::limits()) {
            found->second.emplace_back(limit.rate, limit.burst, now_);
        }
    }
    return found->second[static_cast<std::size_t>(kind)];
}

int DmServer::next_int(int max) {
    if (max <= 0) {
        return 0;
    }
    return static_cast<int>(rng_() % static_cast<std::uint32_t>(max));
}

double DmServer::next_double() {
    return static_cast<double>(rng_()) / 4294967296.0;
}

}  // namespace skynet::net
