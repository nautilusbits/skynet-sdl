#include "gameplay/enemies/robots.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <string_view>
#include <utility>
#include <vector>

#include <cstdint>

#include "retroeng/physics/intersect.h"
#include "retroeng/physics/primitives.h"
#include "audio/sound_bank.h"
#include "audio/sound_ids.h"
#include "world/behaviour/tick_window.h"
#include "gameplay/weapons/weapon_system.h"

namespace skynet::enemies {

using retroeng::Vec3;
using retroeng::physics::Box;
using retroeng::physics::CollisionWorld;
using retroeng::physics::Triangle;

namespace {

/// The teleport-in effect's size per two radius units (0x143034).
constexpr float warp_size = 20.0f;

}  // namespace

Robots::Robots(const formats::AisData& ais, EnemyModels& models,
               CollisionWorld& world, weapons::WeaponSystem* weapons, int seed,
               retroeng::SimRandom* random)
    : ais_(ais),
      models_(models),
      world_(world),
      weapons_(weapons),
      owned_rng_(static_cast<std::uint64_t>(seed)),
      rng_(random != nullptr ? random : &owned_rng_),
      part_gone_([this](const Vec3& at, const WreckPart& part) {
          part_exploded(at, part);
      }) {
    improved_seed_ = rng_->state();
    set_difficulty(Difficulty::medium);
    if (weapons_ != nullptr) {
        weapons_->shot_heard = [this](const Vec3& from) { heard_shot(from); };
        weapons_->report_heard = [this](const weapons::ShotReport& r) {
            heard_impact(r);
        };
    }
}

retroeng::SimRandom Robots::new_improved_rng() {
    return retroeng::SimRandom(mix(improved_seed_ + all_.size()));
}

int Robots::next_sense_phase() {
    sense_phase_ = (sense_phase_ + 1) & 3;
    return sense_phase_;
}

void Robots::set_difficulty(const Difficulty& difficulty) {
    difficulty_ = difficulty;
    if (weapons_ != nullptr) {
        weapons_->damage_to_enemies = difficulty.damage_to_enemy;
        weapons_->damage_to_player = difficulty.damage_to_player;
    }
}

std::vector<Enemy*> Robots::active() const {
    std::vector<Enemy*> out;
    for (const auto& robot : all_) {
        if (robot->alive()) {
            out.push_back(robot.get());
        }
    }
    return out;
}

std::vector<const Enemy*> Robots::listed(const retroeng::Vec3& player) const {
    std::vector<const Enemy*> out;
    for (const auto& robot : all_) {
        if (!robot->alive()) {
            continue;
        }
        const bool near = ai_ == RobotAi::Improved
                              ? behaviour::TickWindow::contains_improved(robot->position(),
                                                              player)
                              : behaviour::TickWindow::contains(robot->position(), player);
        if (near) {
            out.push_back(robot.get());
        }
    }
    return out;
}

void Robots::populate(const formats::MapFile& map) {
    map_ = &map;
    trail_.clear();
    forget_shot();
    int spawns = 0;
    for (const formats::MapEntity& e : map.entities()) {
        if (e.variant() != formats::MapEntityVariant::Sprite) {
            continue;
        }

        if (e.marker_type == 2 && e.enemy_type >= 0) {
            Enemy& robot = add(e.enemy_type,
                               Vec3{static_cast<float>(e.x),
                                    -static_cast<float>(e.y + marker_lift),
                                    -static_cast<float>(e.z)},
                               0.0f, e.file_offset);
            if (e.param8 > 0 && (e.state_byte & 4) != 0) {
                robot.set_death_act(e.param8);
                robot.set_death_state(e.state_byte);
            }

            if (robot.state() == 11 && e.link_next > 0) {
                robot.set_on_path(true);
                if (paths != nullptr) {
                    if (behaviour::PathVehicle* vehicle = paths->get(e.file_offset)) {
                        vehicle->stand_at(robot.position());
                    }
                }
                robot.set_indestructible(
                    (robot.type() != nullptr ? robot.type()->hit_points : 0) ==
                    0);
            }

            if (e.param16 > 0) {
                robot.make_dormant(static_cast<float>(e.param16));
            }
        } else if (!e.is_marker() && e.act_type == 0xF3 &&
                   spawns < max_spawns) {
            ++spawns;
            // 0x12a4f0: the sprite's own X/Y/Z, facing +Z, no act.
            Enemy& robot =
                add(e.param16 & 0xFFFF,
                    Vec3{static_cast<float>(e.x), -static_cast<float>(e.y),
                         -static_cast<float>(e.z)},
                    0.0f, e.file_offset, e.file_offset);
            robot.hide_until_spawned();
        }
    }
}

Enemy& Robots::add(int type, Vec3 position, float yaw, int marker_offset,
                   int spawn_source) {
    position = stand_on_floor(type, position);
    auto robot = std::make_unique<Enemy>(*this, type, position, yaw,
                                         marker_offset);
    robot->set_spawn_source(spawn_source);
    Enemy* raw = robot.get();
    all_.push_back(std::move(robot));
    add_targets(*raw);
    return *raw;
}

void Robots::add_targets(Enemy& robot) {
    if (weapons_ == nullptr) {
        return;
    }

    for (EnemyPart* p : robot.segments()) {
        if (!p->gone) {
            weapons_->targets().add(p);
        }
    }
}

void Robots::sync_targets(Enemy& robot) {
    if (weapons_ == nullptr) {
        return;
    }

    for (EnemyPart* p : robot.segments()) {
        if (robot.dead() || p->gone) {
            weapons_->targets().remove(p);
        } else {
            weapons_->targets().add(p);
        }
    }
}

void Robots::remove_targets(Enemy& robot) {
    if (weapons_ == nullptr) {
        return;
    }

    for (EnemyPart* p : robot.segments()) {
        weapons_->targets().remove(p);
    }
}

int Robots::id(const Enemy& robot) {
    return robot.marker_offset() >= 0 ? robot.marker_offset()
                                      : robot.spawn_source();
}

bool Robots::outdoor() const {
    return map_ != nullptr && map_->is_outdoor();
}

std::optional<SavedTrail> Robots::save_trail() const {
    if (!trail_.ready()) {
        return std::nullopt;
    }

    return trail_.save(clock_);
}

void Robots::restore_trail(const std::optional<SavedTrail>& saved) {
    trail_.clear();
    if (!saved) {
        return;
    }

    clock_ = saved->clock;
    trail_.restore(*saved);
}

Vec3 Robots::stand_on_floor(int type, Vec3 position) {
    int h = 0;
    if (type >= 0 && type < static_cast<int>(ais_.types().size()) &&
        ais_.types()[static_cast<std::size_t>(type)].record.size() > 6) {
        h = static_cast<int>(
            ais_.types()[static_cast<std::size_t>(type)].record[6]);
    }
    if (h == 0) {
        return position;
    }

    const float s = stand_surface(position);
    if (std::fabs(s - position.y) > static_cast<float>(stand_window)) {
        return position;
    }

    const int sign = h > 0 ? 1 : (h < 0 ? -1 : 0);
    position.y = s + static_cast<float>(h + 2 * sign);
    return position;
}

float Robots::stand_surface(const Vec3& position) {
    const int x = static_cast<int>(std::nearbyint(position.x));
    const int z = static_cast<int>(std::nearbyint(-position.z));
    const int cx0 = std::max(x - 0x200, 0) >> 10;
    const int cz0 = std::max(z - 0x200, 0) >> 10;
    const float top = position.y + static_cast<float>(stand_window);
    const float bottom = position.y - static_cast<float>(stand_window);
    float mesh = -std::numeric_limits<float>::infinity();
    std::optional<float> ground;
    const Vec3 from{position.x, surface_gather, position.z};
    surface_tris_.clear();
    world_.gather(Box{{position.x - 0.5f, -surface_gather, position.z - 0.5f},
                      {position.x + 0.5f, surface_gather, position.z + 0.5f}},
                  surface_tris_);
    for (const Triangle& tri : surface_tris_) {
        float d = 0.0f;
        if (!retroeng::physics::intersect::ray(from, -Vec3::unit_y(), tri, d)) {
            continue;
        }

        const float y = surface_gather - d;
        if (tri.owner < 0) {
            // The WLD heightfield.
            ground = ground.has_value() ? std::max(*ground, y) : y;
            continue;
        }

        if (y < bottom || y > top || tri.cross().y <= 0.0f || y <= mesh) {
            continue;
        }

        if (map_ != nullptr) {
            const formats::MapEntity* e = map_->try_get_entity_at(tri.owner);
            if (e == nullptr ||
                e->variant() != formats::MapEntityVariant::Mesh ||
                e->is_actor()) {
                continue;
            }
            const int dx = e->cell_x - cx0;
            const int dz = e->cell_z - cz0;
            if ((dx != 0 && dx != 1) || (dz != 0 && dz != 1)) {
                continue;
            }
        }

        mesh = y;
    }

    const float floor = ground.value_or(-0xE10);
    return std::isinf(mesh) || floor > mesh ? floor : mesh;
}

void Robots::retire(const std::vector<int>& offsets) {
    const std::unordered_set<int> set(offsets.begin(), offsets.end());
    for (const auto& robot : all_) {
        if (set.count(id(*robot)) != 0 && robot->retire()) {
            remove_targets(*robot);
        }
    }
}

void Robots::shoot_off(const std::map<int, std::uint64_t>& parts) {
    for (const auto& robot : all_) {
        const auto it = parts.find(id(*robot));
        if (robot->dead() || it == parts.end()) {
            continue;
        }

        robot->shoot_off(it->second);
        sync_targets(*robot);
    }
}

void Robots::detach() {
    if (weapons_ != nullptr) {
        weapons_->shot_heard = nullptr;
        weapons_->report_heard = nullptr;
    }

    for (const auto& robot : all_) {
        remove_targets(*robot);
    }

    blasts_.clear();
    wreckage_.clear();
}

std::vector<RobotSnapshot> Robots::snapshot() const {
    std::vector<RobotSnapshot> out;
    out.reserve(all_.size());
    for (const auto& robot : all_) {
        out.push_back(robot->snapshot());
    }
    return out;
}

bool Robots::restore(const std::vector<RobotSnapshot>& robots) {
    if (robots.size() != all_.size()) {
        return false;
    }

    for (std::size_t i = 0; i < robots.size(); ++i) {
        if (robots[i].marker_offset != all_[i]->marker_offset() ||
            robots[i].spawn_source != all_[i]->spawn_source()) {
            return false;
        }
    }

    blasts_.clear();
    forget_shot();
    wreckage_.clear();
    spawn_run_done_ = true;  // a saved map was run long ago
    for (std::size_t i = 0; i < robots.size(); ++i) {
        Enemy& robot = *all_[i];
        const bool died = robot.restore(robots[i]);
        sync_targets(robot);
        if (died) {
            if (robot.on_path() && paths != nullptr) {
                paths->kill(robot.marker_offset());
            }
        }
    }

    return true;
}

bool Robots::spawn(int source) {
    bool any = false;
    for (const auto& robot : all_) {
        if (robot->spawn_source() == source && robot->spawn_in()) {
            any = true;
        }
    }
    return any;
}

void Robots::tick(float dt, const std::optional<Vec3>& player) {
    if (player.has_value()) {
        centre_ = *player;
    }

    const double frames = std::floor(clock_ * dos_fps);
    clock_ += dt;
    frame_due_ = std::floor(clock_ * dos_fps) > frames;
    if (player.has_value()) {
        // The soldier moves before the robots (0x12251b).
        trail_.record(*player,
                      static_cast<int>(clock_ * PlayerTrail::stamp_rate));
    }

    const bool all = !spawn_run_done_ || !centre_.has_value();
    spawn_run_done_ = true;
    int cx = 0;
    int cz = 0;
    if (centre_.has_value()) {
        cx = behaviour::TickWindow::cell_x(*centre_);
        cz = behaviour::TickWindow::cell_z(*centre_);
    }

    if (ai_ == RobotAi::Improved) {
        deal_tokens(dt);
    }

    // Render interpolation: every robot's pose now becomes the one this tick's
    // frames glide from (Enemy::keep_pose), windowed or not.
    for (const auto& robot_ptr : all_) {
        robot_ptr->keep_pose();
    }

    int ticked = 0;
    for (const auto& robot_ptr : all_) {
        Enemy& r = *robot_ptr;
        if (r.on_path() && r.dead()) {
            if (paths != nullptr) {
                paths->kill(r.marker_offset());  // retired on an earlier visit
            }
        } else if (r.on_path() && r.alive() && paths != nullptr) {
            Vec3 at;
            float yaw = 0.0f;
            if (paths->try_get_pose(r.marker_offset(), at, yaw)) {
                r.set_position(at);  // the machine keeps its own window
                r.set_yaw(yaw);
                r.update_transforms();
            }
        }

        if (r.dead() || r.hidden() || r.on_path()) {
            continue;  // a dormant robot ticks: state 12 watches for him
        }

        if (!all && ai_ == RobotAi::Improved) {
            if (!behaviour::TickWindow::contains_improved(r.position(), *centre_) &&
                !r.awaits_shooter()) {
                continue;
            }
        } else if (!all && (std::abs(behaviour::TickWindow::cell_x(r.position()) - cx) >
                                behaviour::TickWindow::reach ||
                            std::abs(behaviour::TickWindow::cell_z(r.position()) - cz) >
                                behaviour::TickWindow::reach)) {
            continue;
        }

        r.tick(dt, player);
        ++ticked;
    }

    ticked_ = ticked;
    wreckage_.tick(dt, world_, part_gone_);

    for (int i = static_cast<int>(blasts_.size()) - 1; i >= 0; --i) {
        float left = blasts_[static_cast<std::size_t>(i)].first;
        left -= dt;
        if (left > 0.0f) {
            blasts_[static_cast<std::size_t>(i)].first = left;
            continue;
        }

        const Vec3 at = blasts_[static_cast<std::size_t>(i)].second;
        blasts_.erase(blasts_.begin() + i);
        death_blast_at(at);
    }
}

void Robots::death_blast_at(const Vec3& at) {
    // Map records (cars, pumps) through the weapons' record path:
    // FUN_00124886 strikes them too.
    if (weapons_ != nullptr) {
        weapons::WeaponSystem& w = *weapons_;
        w.blast_at(
            at, static_cast<float>(Enemy::death_blast), nullptr, -1,
            [&w](Damageable& t) { return w.targets().owner_of(&t) < 0; },
            [](float d, float pad) {
                return static_cast<float>(Enemy::death_blast_damage(d, pad));
            });
    }

    if (weapons_ != nullptr && weapons_->player != nullptr &&
        weapons_->player->alive()) {
        Damageable& player = *weapons_->player;
        const float dmg = static_cast<float>(
            Enemy::death_blast_damage(retroeng::distance(at, player.centre())));
        if (dmg > 0.0f && clear(at, player.centre())) {
            player.take_damage(
                Damage{dmg, DamageKind::Blast, at, false});
        }
    }

    // Each segment by its own origin and model radius (FUN_00124886 walks
    // the records). A snapshot of the segments: a death spawns or retires
    // nothing here, but a kill can shoot parts off.
    std::vector<EnemyPart*> parts;
    for (const auto& robot : all_) {
        parts.insert(parts.end(), robot->segments().begin(),
                     robot->segments().end());
    }

    for (EnemyPart* p : parts) {
        if (!p->alive()) {
            continue;
        }

        const Vec3 origin = p->blast_origin();
        const float ed = static_cast<float>(Enemy::death_blast_damage(
            retroeng::distance(at, origin), p->blast_pad()));
        if (ed > 0.0f && clear(at, origin)) {
            p->take_damage(Damage{ed, DamageKind::Blast, at, false});
        }
    }
}

bool Robots::clear(const Vec3& from, const Vec3& to) const {
    const Vec3 d = to - from;
    const float len = d.length();
    if (len < 1.0f) {
        return true;
    }

    retroeng::physics::Hit hit;
    return !world_.raycast(from, d / len, len - 1.0f, hit);
}

// ----------------------------------------------------- what the robots ask for

void Robots::sound(int id, const Vec3& at, AisSoundSource source) {
    if (id < 0 || sounds == nullptr) {
        return;
    }

    // DOS plays the AIS frame sounds at the id's own volume and pitch
    // (FUN_0012f018); the kind lets the ENHANCED rules muffle them and cap
    // the movement ones.
    using Placed = audio::SoundBank::Placed;
    const Placed kind =
        source == AisSoundSource::Frame ? Placed::RobotMove : Placed::Robot;
    sounds->play_dos_3d(id, at, kind);
}

void Robots::hit_sound(const Vec3& at) {
    if (sounds != nullptr) {
        sounds->play_3d("HIT2.RAW", at, -4.0f);
    }
}

void Robots::hurt_player(float points, DamageKind kind, const Vec3& at) {
    if (weapons_ != nullptr && weapons_->player != nullptr) {
        weapons_->player->take_damage(Damage{points, kind, at, false});
    }
}

weapons::EffectKind Robots::flash_of(int state) {
    return state == walker_state ? weapons::EffectKind::Flash
                                 : weapons::EffectKind::AddedFlash;
}

void Robots::shoot(Enemy& robot, int ammo_type, const Vec3& muzzle,
                   const Vec3& dir, float speed) {
    if (weapons_ == nullptr) {
        return;
    }

    weapons_->enemy_fire(robot, ammo_of(*weapons_, ammo_type), muzzle, dir,
                         speed, flash_of(robot.state()));
    noise(muzzle, NoiseKind::RobotShot);
}

void Robots::bomb(Enemy& robot, int ammo_type, const Vec3& at) {
    if (weapons_ == nullptr) {
        return;
    }

    weapons_->enemy_drop(robot, ammo_of(*weapons_, ammo_type), at,
                         Vec3{0.0f, -Enemy::bomb_speed, 0.0f},
                         Enemy::bomb_fall);
}

float Robots::blast_strength(int ammo_type) const {
    // A negative damage is a radial one (AmmoRecord).
    return weapons_ == nullptr
               ? 0.0f
               : static_cast<float>(
                     std::max(-ammo_of(*weapons_, ammo_type).damage, 0));
}

namespace {

/// Hearing radii by NoiseKind (units); a noise behind the level is heard at
/// half.
constexpr float noise_reach[] = {1500.0f, 600.0f, 2500.0f};
/// The WeaponSystem report kinds heard: a shell's burst, a shot's impact.
constexpr std::string_view burst_report = "burst";
constexpr std::string_view impact_report = "impact";
constexpr std::string_view wall_report = "wall";

}  // namespace

void Robots::noise(const Vec3& at, NoiseKind kind) {
    if (ai_ != RobotAi::Improved) {
        return;
    }

    const auto slot = static_cast<std::uint32_t>(noise_seq_) % noise_ring;
    noises_[slot] = Noise{at, noise_reach[static_cast<int>(kind)]};
    noise_seq_ = static_cast<int>(static_cast<std::uint32_t>(noise_seq_) + 1u);
}

void Robots::heard_shot(const Vec3& from) {
    shot_from_ = from;
    shot_clock_ = clock_;
    noise(from, NoiseKind::Shot);
}

// His shot striking near a robot is a shot at it.
void Robots::heard_impact(const weapons::ShotReport& r) {
    if (r.weapon >= 0 && (r.what == burst_report || r.what == impact_report ||
                          r.what == wall_report)) {
        near_miss(r.point);
    }

    if (r.what == burst_report) {
        noise(r.point, NoiseKind::Blast);
    } else if (r.what == impact_report) {
        noise(r.point, NoiseKind::Shot);
    }
}

bool Robots::heard(const Vec3& ear, int& seq, Vec3& at) const {
    at = Vec3{};
    float best = std::numeric_limits<float>::max();
    const std::uint32_t gap = static_cast<std::uint32_t>(noise_seq_) -
                              static_cast<std::uint32_t>(seq);
    const std::uint32_t pending =
        std::min(gap, static_cast<std::uint32_t>(noise_ring));
    for (std::uint32_t i = pending; i > 0; --i) {
        const std::uint32_t index =
            (static_cast<std::uint32_t>(noise_seq_) - i) % noise_ring;
        const Noise& n = noises_[index];
        const float d = retroeng::distance(n.at, ear);
        if (n.reach <= 0.0f || d > n.reach || d >= best) {
            continue;
        }

        retroeng::physics::Hit hit;
        if (d > n.reach * 0.5f && d >= 1.0f &&
            world_.raycast(n.at, (ear - n.at) / d, d - 1.0f, hit)) {
            continue;
        }

        best = d;
        at = n.at;
    }

    seq = noise_seq_;
    return best < std::numeric_limits<float>::max();
}

void Robots::deal_tokens(float dt) {
    int waiting = 0;
    for (const auto& r : all_) {
        r->age_combat(dt);
        waiting += !r->holds_token() && r->wants_token() ? 1 : 0;
    }

    int held = 0;
    for (const auto& r : all_) {
        if (!r->holds_token()) {
            continue;
        }

        const bool yield = r->burst_over() && waiting > 0;
        if (!r->keeps_token() || held >= max_attackers || yield) {
            waiting -= yield ? 1 : 0;
            r->drop_token();
            continue;
        }

        if (r->burst_over()) {
            r->take_token();  // nobody waits: a new burst
        }
        ++held;
    }

    // The free tokens go to the nearest waiting (#91): in the list's order a
    // far robot kept a near drone from its turn.
    std::vector<Enemy*> waiters;
    for (const auto& r : all_) {
        if (!r->holds_token() && r->wants_token()) {
            waiters.push_back(r.get());
        }
    }
    if (centre_.has_value()) {
        const Vec3 at = *centre_;
        std::stable_sort(waiters.begin(), waiters.end(),
                         [&at](const Enemy* a, const Enemy* b) {
                             return retroeng::distance(a->position(), at) <
                                    retroeng::distance(b->position(), at);
                         });
    }

    for (Enemy* r : waiters) {
        if (held >= max_attackers) {
            break;
        }
        r->take_token();
        ++held;
    }
}

void Robots::witness(const Enemy& victim) {
    if (ai_ != RobotAi::Improved) {
        return;
    }

    const Vec3 origin = shot_origin(victim.position());
    for (const auto& r : all_) {
        if (r.get() == &victim || !listens(*r)) {
            continue;
        }

        const float d = retroeng::distance(r->position(), victim.position());
        if (d <= Enemy::witness_near ||
            (d <= Enemy::witness_sight && r->watches(victim.position()))) {
            r->witnessed(origin);
        }
    }
}

void Robots::near_miss(const Vec3& at) {
    if (ai_ != RobotAi::Improved) {
        return;
    }

    const Vec3 origin = shot_origin(at);
    for (const auto& r : all_) {
        if (listens(*r) && (r->position() - at).length_squared() <=
                               Enemy::near_miss * Enemy::near_miss) {
            r->witnessed(origin);
        }
    }
}

bool Robots::listens(const Enemy& r) {
    return r.alive() && !r.hidden() && r.dormant_distance() <= 0.0f;
}

void Robots::forget_shot() {
    shot_from_.reset();
    shot_clock_ = 0.0;
}

Vec3 Robots::shot_origin(const Vec3& none) const {
    if (shot_from_ && clock_ - shot_clock_ <= shot_memory) {
        return *shot_from_;
    }
    return none;
}

void Robots::alarm(const Enemy& from) {
    const float reach2 = Enemy::alarm_radius * Enemy::alarm_radius;
    for (const auto& r : all_) {
        if (r.get() == &from || !r->alive() || r->hidden() ||
            r->dormant_distance() > 0.0f) {
            continue;
        }

        if ((r->position() - from.position()).length_squared() <=
            reach2) {
            r->alarmed(from.position());
        }
    }
}

const weapons::AmmoRecord& Robots::ammo_of(
    const weapons::WeaponSystem& weapons, int ammo_type) {
    const auto& table = weapons.table().ammo;
    if (ammo_type >= 0 &&
        ammo_type < static_cast<int>(table.size())) {
        return table[static_cast<std::size_t>(ammo_type)];
    }
    return table[static_cast<std::size_t>(fallback_ammo)];
}

void Robots::raise_death_act(int act, int marker, Enemy& robot) {
    if (death_act) {
        death_act(RobotActEvent{act, marker, &robot});
    }
}

void Robots::part_exploded(const Vec3& at, const WreckPart& part) {
    if (sounds != nullptr) {
        sounds->play_3d(audio::SoundIds::explosion1 + cosmetic.next(4), at,
                        -4.0f);
    }
    const float size = part.model != nullptr
                           ? (part.model->bounds.max -
                              part.model->bounds.min)
                                 .length()
                           : 60.0f;
    if (weapons_ != nullptr) {
        weapons_->explosion(at, Enemy::death_effect_bank, size * 0.55f);
    }
    blasts_.push_back({Enemy::death_blast_delay, at});
    noise(at, NoiseKind::Blast);
}

bool Robots::explodes_on_death(const formats::EnemyType* type) {
    if (type == nullptr) {
        return false;
    }

    const std::uint32_t spec =
        type->record.size() > 4
            ? type->record[4]
            : (type->death.empty() ? 1u : 2u);
    if (spec <= 1) {
        return spec == 1;
    }

    const int kind =
        type->death_kind.value_or(
            type->death.size() == 1 && type->death[0].x == 0 &&
                    type->death[0].y == 0 && type->death[0].z == 0
                ? 0
                : 1);
    return kind == 1;
}

void Robots::destroyed(Enemy& robot, bool trap) {
    const Vec3 centre =
        robot.position() + Vec3{0.0f, robot.body_height() * 0.5f, 0.0f};
    if (trap && sounds != nullptr) {
        sounds->play_3d(Enemy::trap_sound, centre, -2.0f);
    }

    // EnemyKill recurses into the segments first; each one throws its parts
    // and explodes or not by its own spec. A turret (kind 0 throughout) only
    // throws: its head flies off and goes off where it lands.
    wreckage_.throw_parts(robot, *this);
    for (EnemyPart* seg : robot.root().walk()) {
        if (seg->gone || !explodes_on_death(seg->type)) {
            continue;
        }

        if (seg == &robot.root()) {
            if (sounds != nullptr) {
                // 0x124793: one of the four, as a segment's (0x21 + rand & 3).
                sounds->play_3d(audio::SoundIds::explosion1 + cosmetic.next(4),
                                centre, -2.0f);
            }
            if (weapons_ != nullptr) {
                weapons_->explosion(centre, Enemy::death_effect_bank,
                                    robot.body_size() * 0.55f);
            }
            blasts_.push_back({Enemy::death_blast_delay, robot.position()});
            noise(robot.position(), NoiseKind::Blast);
        } else {
            explode(*seg);
        }
    }

    if (robot.on_path() && paths != nullptr) {
        paths->kill(robot.marker_offset());
    }

    remove_targets(robot);
    if (died) {
        died(robot);
    }
}

void Robots::explode(const EnemyPart& seg) {
    const Vec3 at = seg.world.translation();
    if (sounds != nullptr) {
        sounds->play_3d(audio::SoundIds::explosion1 + cosmetic.next(4), at,
                        -4.0f);
    }
    const float size =
        seg.model != nullptr
            ? (seg.model->bounds.max - seg.model->bounds.min).length()
            : 60.0f;
    if (weapons_ != nullptr) {
        weapons_->explosion(at, Enemy::death_effect_bank, size * 0.55f);
    }
    blasts_.push_back({Enemy::death_blast_delay, at});
    noise(at, NoiseKind::Blast);
}

void Robots::part_destroyed(Enemy& robot, EnemyPart& part) {
    robot.update_transforms();
    wreckage_.throw_parts(part, robot, *this);
    for (EnemyPart* seg : part.walk()) {
        if (seg->gone) {
            continue;
        }

        if (explodes_on_death(seg->type)) {
            explode(*seg);
        }

        seg->gone = true;
        if (weapons_ != nullptr) {
            weapons_->targets().remove(seg);
        }
    }

    if (part_lost) {
        part_lost(robot);
    }
}

void Robots::woke(Enemy& robot, const Vec3& player) {
    // 0x13c2d1: the radius, rounded; the effect half of it toward him.
    const int half =
        ((static_cast<int>(robot.blast_pad() * 256.0f) + 0x80) >> 8) >> 1;
    const Vec3 to = player - robot.position();
    const Vec3 at = robot.position() +
                    (to.length_squared() > 0.0f
                         ? retroeng::normalize(to) * static_cast<float>(half)
                         : Vec3::zero());
    if (weapons_ != nullptr) {
        weapons_->warp(at, Enemy::trap_effect_bank, robot.body_size() * 0.55f,
                       static_cast<float>(half) * warp_size /
                           weapons::WeaponSystem::dos_scale_unit);
    }
    sound(Enemy::trap_sound, at, AisSoundSource::Script);
    sound(Enemy::trap_sound, robot.position(), AisSoundSource::Script);
}

}  // namespace skynet::enemies
