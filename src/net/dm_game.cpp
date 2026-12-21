// Port of SkyNet.Game/Net/DmGame.cs: the order of a deathmatch's frame, what
// the wire's events do here, the round. How it starts: dm_game_start.cpp.

#include "net/dm_game.h"

#include <algorithm>
#include <limits>
#include <utility>

#include "audio/player_sounds.h"
#include "audio/sound_bank.h"
#include "gameplay/campaign/game_session.h"
#include "gameplay/campaign/soldier.h"
#include "gameplay/enemies/enemy.h"
#include "gameplay/enemies/enemy_models.h"
#include "gameplay/player/player_controller.h"
#include "gameplay/vehicles/hull.h"
#include "gameplay/vehicles/vehicle_rig.h"
#include "gameplay/weapons/weapon_data.h"
#include "gameplay/weapons/weapon_system.h"
#include "net/dm_avatar_table.h"
#include "net/dm_bots.h"
#include "net/dm_client.h"
#include "net/dm_host.h"
#include "net/dm_server.h"
#include "net/dm_text.h"
#include "net/net_demo.h"
#include "net/parked_vehicle_colliders.h"
#include "retroeng/core/log.h"
#include "world/water/water_breath.h"

namespace skynet::net {

using missions::VehicleMode;
using retroeng::Vec2;

DmGame::DmGame(campaign::GameSession& session, std::unique_ptr<DmLink> link,
               NetDemoPlayer* replay)
    : session_(session),
      link_(std::move(link)),
      lines_(session, *link_),
      bodies_(session, *link_,
              [this](DmAvatar& body, float points) {
                  on_avatar_hit(body, points);
              }),
      ride_(session, *link_),
      items_(session, *link_),
      detector_(session, bodies_),
      recording_(session, *link_, bodies_),
      commands_(*this, session) {
    if (replay != nullptr) {
        demo_view_ = std::make_unique<DmDemoView>(session, *link_, bodies_,
                                                  lines_, *replay);
    }

    models_ = std::make_unique<enemies::EnemyModels>(&session_.data());
    parked_ = std::make_unique<ParkedVehicleColliders>(
        [this]() { return vehicles(); }, *models_);
    hook_session();
    link_->wire(*this);
}

DmGame::~DmGame() { dispose(); }

void DmGame::hook_session() {
    session_.deathmatch_hooks.use = [this]() { return use_vehicle(); };
    // The other players' bodies block the soldier as his blocks theirs (on
    // foot; a vehicle is its own business).
    session_.deathmatch_hooks.block = [this](const Vec3& before,
                                             const Vec3& after) {
        return ride_.driving() != 0 ? after : bodies_.block(before, after);
    };
    if (ride_.rig() != nullptr) {
        ride_.rig()->hull().remote = [this](float points) { self_hit(points); };
    }

    // The own soldier and his ride move in the player's world, which holds
    // only the map and the robots.
    session_.world().add(*parked_);
    session_.player_world().add(*parked_);
    session_.weapons().shot = [this](int record, const Vec3& from,
                                     const Vec3& dir) {
        on_shot(record, from, dir);
    };
    session_.soldier().remote = [this](float points) { self_hit(points); };
}

void DmGame::unhook_session() {
    session_.weapons().shot = nullptr;
    session_.soldier().remote = nullptr;
    session_.soldier().full_health = campaign::Soldier::max_health;
    session_.deathmatch_hooks.use = nullptr;
    session_.deathmatch_hooks.block = nullptr;
    ride_.release();
    session_.world().remove(*parked_);
    session_.player_world().remove(*parked_);
    session_.deathmatch_hooks.drop = nullptr;
    session_.deathmatch_hooks.level_blast = nullptr;
    session_.end_deathmatch();
    session_.player().class_speed = 1.0f;
    session_.player().head_bob = player::HeadBob::On;
    session_.player().foot = player::FootRules::Dos;
    // The class's kit stays in the arena.
    session_.weapons().inventory().take(
        weapons::WeaponTable::motion_detector);
}

void DmGame::dispose() {
    if (disposed_) {
        return;
    }
    disposed_ = true;

    commands_.remove();
    engines_.stop();
    unhook_session();
    bodies_.clear();
    link_->close();
}

void DmGame::register_commands(retroeng::commands::CommandRegistry& commands) {
    commands_.add(commands);
}

// ---- live state ----

bool DmGame::detector_active() const {
    return spawned_ && ride_.driving() == 0 && session_.soldier().alive() &&
           death_view() == 0.0f &&
           session_.weapons().inventory().primary() ==
               weapons::WeaponTable::motion_detector;
}

bool DmGame::machine_vision() const {
    return local_class() == DmClass::Terminator && spawned_ &&
           session_.soldier().alive() && death_view() == 0.0f &&
           !session_.breath().is_under();
}

NetDemoPlayer* DmGame::replay() const {
    return demo_view_ ? &demo_view_->player() : nullptr;
}

bool DmGame::own_view() const { return !demo_view_ || demo_view_->own_view(); }

bool DmGame::input_blocked() const {
    return demo_view_ ? demo_view_->camera != DmDemoView::Camera::Free
                      : !spawned_ || chat_.is_open() || round_over_.has_value();
}

std::optional<std::string> DmGame::centre() const {
    return screen_.centre(clock_);
}

float DmGame::death_view() const {
    return own_view() ? screen_.death_view(clock_) : 0.0f;
}

DmScreen::DeathPose DmGame::death_pose(float eye, float pitch) const {
    return DmScreen::death_pose(death_view(), eye, pitch);
}

std::vector<const DmPlayer*> DmGame::scoreboard() const {
    return DmServer::rank(players(), settings().goal);
}

void DmGame::show_centre(std::string text, double seconds) {
    screen_.show_centre(std::move(text), seconds, clock_);
}

// ---- every frame ----

void DmGame::frame(float seconds) {
    clock_ += seconds;
    recording_.set_clock(clock_);
    if (demo_view_) {
        demo_view_->player().advance(seconds);
    }
    link_->update(seconds);

    if (demo_view_) {
        replay_local();
    }

    bodies_.step(seconds);
    lines_.note_seats();
    engines_.update(bodies_.all(),
                    level_up_ ? DmEngines::Arena::Up : DmEngines::Arena::Away,
                    session_.sounds());
    chat_.expire(clock_);
    screen_.fade(seconds);
    firing_ = std::max(0.0f, firing_ - seconds);
    detector_.tick(seconds, detector_active() ? DmDetector::Own::Reading
                                              : DmDetector::Own::Off);
    if (demo_view_) {
        replay_camera(seconds);
        return;
    }

    if (spawned_) {
        if (session_.soldier().alive() && !round_over_.has_value()) {
            items_.ask(clock_);
        }
        send_pose(seconds);
    }

    record_keyframe();
}

int DmGame::pose_flags() const {
    const player::PlayerController& player = session_.player();
    int flags = DmProtocol::weapon_bits(ride_.weapon_in_hand());
    if (Vec2{player.velocity.x, player.velocity.z}.length() > 1.0f) {
        flags |= DmProtocol::flag_moving;
    }
    if (firing_ > 0.0f) {
        flags |= DmProtocol::flag_firing;
    }
    if (detector_active()) {
        flags |= DmProtocol::flag_scanner;
    }
    if (!session_.soldier().alive()) {
        flags |= DmProtocol::flag_dead;
    }
    return flags;
}

void DmGame::send_pose(float seconds) {
    const player::PlayerController& player = session_.player();
    const int flags = pose_flags();
    const float car_yaw = ride_.car_yaw();
    link_->send_pose(player.position, player.yaw, player.pitch, flags, seconds,
                     car_yaw);
    recording_.pose(flags, car_yaw, ride_.weapon_in_hand());
}

void DmGame::replay_local() {
    demo_view_->take_local(
        [this](const DmDemoView::State& state) {
            spawned_ = state.spawned;
            session_.soldier().health = state.dead ? 0.0f : state.health;
            session_.soldier().armour = state.armour;
            if (state.dead) {
                screen_.lie(clock_);
            } else {
                screen_.revive();
            }
        },
        [this]() { firing_ = firing_hold; });
}

void DmGame::replay_camera(float seconds) {
    const DmDemoView::Seat seated = ride_.driving() != 0
                                        ? DmDemoView::Seat::Vehicle
                                        : DmDemoView::Seat::Foot;
    demo_view_->step(seconds, spawned_ ? seated : DmDemoView::Seat::None);
}

void DmGame::capture(DmFrame& frame) {
    std::vector<DmAvatar> bodies;
    bodies.reserve(bodies_.all().size() + 1);
    const int skip = demo_view_ ? demo_view_->hidden()
                                : std::numeric_limits<int>::min();
    for (const auto& [id, avatar] : bodies_.all()) {
        if (id == skip) {
            continue;
        }
        bodies.push_back(avatar);
    }
    if (demo_view_ && demo_view_->body() != nullptr && !own_view()) {
        bodies.push_back(*demo_view_->body());
    }
    frame.capture(bodies, vehicles());
    nav_view_.capture(frame, bots_.get());
}

std::vector<DmAvatarLook> DmGame::looks() const {
    std::vector<DmAvatarLook> looks;
    for (const auto& [id, p] : link_->players()) {
        (void)id;
        const DmAvatarLook look =
            DmAvatarTable::get(DmAvatarTable::resolve(p.avatar, p.cls));
        const bool seen = std::any_of(
            looks.begin(), looks.end(),
            [&look](const DmAvatarLook& l) { return l.number == look.number; });
        if (!seen) {
            looks.push_back(look);
        }
    }

    return looks;
}

// ---- network demos ----

std::string DmGame::start_recording(std::string path,
                                    const formats::GameData* data) {
    if (demo_view_) {
        return "A network demo is playing";
    }

    const std::optional<int> seed =
        is_host() && bots_ ? std::optional<int>(bots_->seed()) : std::nullopt;
    return recording_.start(std::move(path), data, lines_.name_of(local_id()),
                            seed, clock_);
}

std::unique_ptr<NetDemoRecorder> DmGame::stop_recording() {
    return recording_.stop();
}

void DmGame::record_keyframe() {
    if (!level_up_ || !recording_.keyframe_due()) {
        return;
    }

    DmRecording::Local local;
    local.spawned = spawned_;
    local.dead = screen_.dead();
    local.round_over = round_over_;
    if (is_host()) {
        if (host()->level != nullptr) {
            local.overlay = host()->level->overlay();
        }
    } else if (level_ != nullptr) {
        local.overlay = level_->overlay();
    }
    local.car_yaw = ride_.car_yaw();
    local.weapon = ride_.weapon_in_hand();
    recording_.keyframe(local, lines_.name_of(local_id()));
}

void DmGame::on_message(const std::uint8_t* data, std::size_t size) {
    recording_.message(data, size);
}

// ---- the server's word ----

void DmGame::clear_arena() {
    ride_.step_out();
    engines_.stop();
    bodies_.clear();
    lines_.forget_seats();
    spawned_ = false;
    screen_.revive();
    round_over_.reset();
    items_.changed();
}

void DmGame::on_welcome() {
    DmClient* client = link_->client();
    if (demo_view_ && level_up_ && client->settings() &&
        client->settings()->map == session_.map_number()) {
        // A network demo's keyframe on the arena already up (a seek): the view
        // starts afresh from the welcome; the keyframe's level state puts the
        // map back and lays the overlay down.
        clear_arena();
        demo_view_->forget_body();
        screen_.clear_centre();
        bodies_.place_roster();
        return;
    }

    if (level_up_) {
        // Welcomed again: a dedicated server's map rotation. What belonged to
        // the old arena goes (the level mirror too); the new one loads as on a
        // join.
        clear_arena();
        items_.forget_asked();
        level_.reset();
        level_up_ = false;
        show_centre("NEXT MAP", 3.0);
    }

    const DmSettings settings_now = *client->settings();
    retroeng::Log::info(
        "Net", "welcome: player " + std::to_string(client->local_id()) + ", " +
                   dm_text::map_tag(settings_now.map) + " '" +
                   settings_now.arena + "', " +
                   std::to_string(client->players().size()) + " players");
    if (!join_level(settings_now.map)) {
        const std::string map = dm_text::map_tag(settings_now.map);
        retroeng::Log::error("Net", map + " is not in this game's data");
        client->leave();
        if (ended) {
            ended(map + " IS NOT IN THIS GAME'S DATA");
        }
        return;
    }

    for (const LevelUpdate& early : level_early_) {
        on_level_state(early);
    }
    level_early_.clear();
    bodies_.place_roster();
    client->report_level_ready();
}

void DmGame::on_disconnected(const std::string& reason) {
    retroeng::Log::warn("Net", "disconnected: " + reason);
    if (ended) {
        ended(reason);
    }
}

void DmGame::on_level_state(const LevelUpdate& update) {
    if (!level_) {
        level_early_.push_back(update);
        return;
    }
    const bool in_step = level_->in_step();
    if (!level_->apply(update) && in_step) {
        retroeng::Log::warn(
            "Net", "the server's level is of other map data: its state is not "
                   "applied");
        show_centre("MAP DATA DIFFERS FROM THE SERVER", 6.0);
    }
}

void DmGame::on_joined(int id) {
    bodies_.ensure(id);
    if (id != local_id()) {
        lines_.event("NewPlayer", id);
    }
}

void DmGame::on_left(int id) {
    lines_.event("PlayerLeft", id);
    bodies_.remove(id);
}

void DmGame::on_pose(int id, const Vec3& pos, float yaw, float pitch,
                     int flags, float car_yaw) {
    if (id != local_id() && level_up_) {
        bodies_.pose(id, pos, yaw, pitch, flags, car_yaw);
    }
}

void DmGame::on_fired(int id, int weapon, const Vec3& from, const Vec3& dir) {
    if (id == local_id() || !level_up_) {
        return;
    }
    DmAvatar* avatar = bodies_.find(id);
    if (avatar != nullptr) {
        avatar->fired();
    }
    session_.weapons().remote_fire(weapon, from, dir, avatar);
}

void DmGame::on_local_health(float health, float armour, int attacker) {
    campaign::Soldier& soldier = session_.soldier();
    const float before = soldier.health;
    soldier.health = health;
    soldier.armour = armour;
    retroeng::Log::info(
        "Net", "hit by " + lines_.name_of(attacker) + ": health " +
                   dm_text::num0(health) + ", armour " +
                   dm_text::num0(armour * 100.0f) + " %");
    if (health < before && health > 0.0f) {
        if (session_.sounds() != nullptr) {
            session_.sounds()->play_2d("HIT2.RAW", -3.0f);

            // DOS's pain grunt (FUN_00122b52), as Soldier.pained plays it
            // in the campaign.
            session_.sounds()->play_dos_2d(
                audio::PlayerSounds::pain_grunt(session_.cosmetic().next(16)),
                audio::SoundBank::DosOverlap::Skip);
        }
        if (soldier.wounded) {
            soldier.wounded(before - health);
        }
        screen_.hit();
    }
}

void DmGame::on_died(int victim, int killer, int weapon) {
    const bool no_killer =
        killer == victim || killer == 0 || link_->players().count(killer) == 0;
    std::string name;
    if (weapon == DmProtocol::level_blast_weapon) {
        name = "a level blast";
    } else if (weapon >= 0 && weapon < weapons::WeaponTable::weapon_count) {
        name = weapons::WeaponTable::names()[static_cast<std::size_t>(weapon)];
    } else {
        name = "?";
    }
    const std::string who = lines_.name_of(victim);
    retroeng::Log::info(
        "Net", no_killer ? who + " died (" + name + ")"
                         : lines_.name_of(killer) + " killed " + who + " (" +
                               name + ")");
    const DmNetLines::Death how =
        no_killer ? DmNetLines::Death::Alone : DmNetLines::Death::Killed;
    if (victim == local_id()) {
        local_died(killer, how);
        return;
    }

    lines_.died(how, victim, killer);
    DmAvatar* body = bodies_.find(victim);
    if (body == nullptr || !body->die()) {
        return;
    }

    const Vec3 at = body->position + Vec3{0.0f, 50.0f, 0.0f};
    if (session_.sounds() != nullptr) {
        session_.sounds()->play_3d("EXPLO2.RAW", at, -4.0f);
        // DOS sends the victim's grunt9 to the others
        session_.sounds()->play_dos_3d(audio::PlayerSounds::death_grunt, at);
    }
    session_.weapons().explosion(at, enemies::Enemy::death_effect_bank,
                                 90.0f);
}

void DmGame::local_died(int killer, DmNetLines::Death how) {
    // The victim's own line; the others get PlayerDiedN / PlayerSuicideN.
    const bool alone = how == DmNetLines::Death::Alone;
    lines_.event(alone ? "LocalSuicide" : "LocalDied", local_id(), killer);
    ride_.step_out();  // the server took the seat with the death
    session_.soldier().health = 0.0f;
    session_.player().velocity = Vec3{};
    if (session_.sounds() != nullptr) {
        session_.sounds()->play_2d("EXPLO2.RAW", -2.0f);
        // DOS's grunt9 (FUN_00122b52)
        session_.sounds()->play_dos_2d(audio::PlayerSounds::death_grunt);
    }
    screen_.die(clock_);
    show_centre(alone ? "YOU DIED" : "KILLED BY " + lines_.name_of(killer),
                DmProtocol::respawn_delay + 1.0);
}

void DmGame::on_respawned(int id, const DmSpawn& spawn) {
    if (id == local_id()) {
        local_respawned(spawn);
        return;
    }

    if (level_up_) {
        bodies_.ensure(id).spawn_at(spawn.feet, spawn.yaw);
    }
    // DOS's line when another player's state turns alive again (a new
    // round's respawns excepted).
    if (clock_ > restarted_at_ && players().count(id) != 0) {
        lines_.event("PlayerRestart", id);
    }
}

void DmGame::local_respawned(const DmSpawn& spawn) {
    ride_.step_out();
    player::PlayerController& player = session_.player();
    player.spawn(spawn.feet, spawn.yaw);
    player.pitch = 0.0f;
    player.noclip = false;
    player.velocity = Vec3{};
    const DmClass cls = local_class();
    session_.soldier().health = DmProtocol::dos_health;
    session_.soldier().full_health = DmProtocol::dos_health;
    session_.soldier().armour = 0.0f;
    player.class_speed = DmProtocol::speed_factor(cls, settings().classes);
    // DOS's network game does not bob the view.
    player.head_bob = player::HeadBob::Off;
    // The arena's feet: its bots' meshes are baked for them.
    player.foot = player::FootRules::Arena;
    // dm_game.gd _apply_local_class: a HUMAN carries the motion detector from
    // every spawn; a TERMINATOR has none.
    if (cls == DmClass::Human) {
        session_.weapons().inventory().grant(
            weapons::WeaponTable::motion_detector);
    } else {
        session_.weapons().inventory().take(
            weapons::WeaponTable::motion_detector);
    }

    if (screen_.dead()) {
        screen_.revive();
        screen_.clear_centre();
    }

    spawned_ = true;
    retroeng::Log::info("Net", "spawned at " + dm_text::place(spawn.feet));
}

void DmGame::on_vehicle(const DmVehicle& vehicle, DmVehicleEvent why) {
    lines_.seat(vehicle, why);
    if (why == DmVehicleEvent::Wrecked && level_up_) {
        wreck(vehicle);
    }

    if (ride_.follow(vehicle) == DmRide::Word::Hurt) {
        screen_.hit();
    }
}

void DmGame::wreck(const DmVehicle& vehicle) {
    const Vec3 at =
        vehicle.position + Vec3{0.0f, vehicles::Hull::jeep_centre_height, 0.0f};
    if (session_.sounds() != nullptr) {
        session_.sounds()->play_3d("EXPLO2.RAW", at, -2.0f);
    }
    session_.weapons().explosion(
        at, enemies::Enemy::death_effect_bank,
        vehicle.kind == VehicleMode::Hk ? 260.0f : 180.0f);
    lines_.say(vehicle.kind == VehicleMode::Hk ? "AN HK BLEW UP"
                                               : "A JEEP BLEW UP");
}

void DmGame::on_pickup_taken(int key, int by) {
    items_.taken(key, by, level_up_ ? DmItems::Others::Heard
                                    : DmItems::Others::Silent);
}

void DmGame::on_items_changed() { items_.changed(); }

void DmGame::on_class_changed(int id, DmClass cls) { bodies_.wear(id, cls); }

// ---- what this machine's player did ----

void DmGame::on_shot(int record, const Vec3& from, const Vec3& dir) {
    firing_ = firing_hold;
    if (spawned_) {
        recording_.fire(record, from, dir);
        link_->send_fire(record, from, dir);
    }
}

void DmGame::on_avatar_hit(DmAvatar& avatar, float points) {
    const int weapon = ride_.weapon_in_hand();
    if (session_.sounds() != nullptr) {
        session_.sounds()->play_3d("HIT2.RAW", avatar.centre(), -4.0f);
    }
    recording_.hit(avatar.id, points, weapon);
    link_->hit(avatar.id, points, weapon);
}

void DmGame::self_hit(float points) {
    if (!spawned_) {
        return;
    }
    const int weapon = ride_.weapon_in_hand();
    recording_.hit(local_id(), points, weapon);
    link_->self_hit(points, weapon);
}

bool DmGame::use_vehicle() {
    return spawned_ && !demo_view_ && ride_.use();
}

// ---- step 5: chat, the round, the class ----

void DmGame::submit_chat() {
    const std::string text = chat_.text();
    chat_.close();
    send_chat(text);
}

void DmGame::on_chat(int from, const std::string& text) {
    chat_.add(
        (from == 0 ? std::string("SERVER") : lines_.name_of(from)) + ": " +
            text,
        clock_);
}

void DmGame::set_class(DmClass cls) {
    link_->set_class(cls);
    show_centre("NEXT LIFE: " + dm_text::class_name(cls), 2.0);
}

void DmGame::on_match_over(const std::string& reason) {
    round_over_ = reason.empty() ? std::string("ROUND OVER") : reason;
    chat_.close();
    retroeng::Log::info("Net", "round over: " + *round_over_);
}

void DmGame::on_restarted() {
    ride_.step_out();
    restarted_at_ = clock_;
    round_over_.reset();
    items_.changed();
    items_.forget_asked();
    show_centre("NEW ROUND", 2.0);
    retroeng::Log::info("Net", "new round");
}

}  // namespace skynet::net
