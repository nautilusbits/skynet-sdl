// Port of SkyNet.Game/Weapons/WeaponSystem.cs.

#include "gameplay/weapons/weapon_system.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "retroeng/core/log.h"
#include "retroeng/core/prof.h"
#include "retroeng/physics/collision_world.h"
#include "core/game_zones.h"
#include "audio/sound_bank.h"
#include "world/night_moon.h"
#include "gameplay/player/player_controller.h"

namespace skynet::weapons {

namespace {

/// The player's own flash light: this far past the gun, this far off a wall
/// nearer (units).
constexpr float own_flash_ahead = 15.0f;
constexpr float own_flash_pullback = 8.0f;

}  // namespace

const WeaponRecord WeaponSystem::robot_weapon(-1, "ROBOT", -1, 0, 0, 0, 0, 0,
                                              0, -1, -1, 0, -1, -1, 0, 0);

WeaponSystem::WeaponSystem(const WeaponTable& table,
                           retroeng::physics::CollisionWorld& world,
                           DamageTargets* targets, audio::SoundBank* sounds_)
    : sounds(sounds_),
      inventory_(table),
      world_(&world),
      targets_(targets != nullptr ? targets : &owned_targets_) {}

std::optional<RocketEye> WeaponSystem::rocket_eye() const {
    for (const Projectile& p : projectiles_) {
        if (p.followed && !p.done && p.velocity.length_squared() > 1e-6f) {
            const retroeng::Vec3 f = retroeng::normalize(p.velocity);
            return RocketEye{p.position - f * 120.0f + retroeng::Vec3::unit_y() * 10.0f,
                             f};
        }
    }

    return std::nullopt;
}

void WeaponSystem::keep_poses() {
    for (Projectile& p : projectiles_) {
        p.previous = p.position;
    }
    pieces.keep_poses();
}

void WeaponSystem::tick(const WeaponInput& input, const Shooter& shooter,
                        float dt) {
    // Render interpolation: every shot and piece keeps the place the frames
    // glide from.
    keep_poses();
    eye_ = shooter.eye;
    inventory_.tick(dt);
    lock_ = mount == nullptr ? pick(shooter) : nullptr;
    if (mount != nullptr) {
        tick_mounted(*mount, input, shooter, dt);
    } else {
        tick_on_foot(input, shooter, dt);
    }

    {
        const auto zone =
            retroeng::Prof::zone(devtools::GameZones::projectiles);
        step_projectiles(dt);
        step_blasts(dt);
        pieces.step(dt, world_);
    }

    for (std::size_t i = effects_.size(); i-- > 0;) {
        effects_[i].age += dt;
        if (effects_[i].done()) {
            effects_.erase(effects_.begin() + static_cast<std::ptrdiff_t>(i));
        }
    }

    for (std::size_t i = puffs_.size(); i-- > 0;) {
        puffs_[i].age += dt;
        if (puffs_[i].age >= BulletPuff::max_life) {
            puffs_.erase(puffs_.begin() + static_cast<std::ptrdiff_t>(i));
        }
    }

    for (std::size_t i = blasts_.size(); i-- > 0;) {
        blasts_[i].age += dt;
        if (blasts_[i].age >= BlastCloud::max_life) {
            blasts_.erase(blasts_.begin() + static_cast<std::ptrdiff_t>(i));
        }
    }

    for (std::size_t i = impacts_.size(); i-- > 0;) {
        impacts_[i].age += dt;
        if (impacts_[i].age >= ImpactFlash::max_life) {
            impacts_.erase(impacts_.begin() + static_cast<std::ptrdiff_t>(i));
        }
    }

    const float kick = recoil_.length();
    const float back = recoil_return * dt;
    recoil_ = kick <= back ? retroeng::Vec3::zero()
                           : recoil_ - recoil_ * (back / kick);
}

void WeaponSystem::tick_mounted(WeaponMount& gun_mount,
                                const WeaponInput& input,
                                const Shooter& shooter, float dt) {
    gun_mount.tick(inventory_, dt);
    const Shooter aim = gun_mount.aim(shooter);
    if (!input.run) {
        for (Projectile& p : projectiles_) {
            p.followed = false;
        }
    }

    if (input.fire) {
        if (const std::optional<WeaponMount::Triggered> gun =
                gun_mount.trigger(false, inventory_)) {
            const FireResult fired =
                fire_record(gun->record, aim, input.run, dt, gun->mirror);
            gun_mount.fired(false, fired);
            moon_shot(fired, aim);
        }
    }

    if (input.throw_item) {
        if (const std::optional<WeaponMount::Triggered> pod =
                gun_mount.trigger(true, inventory_)) {
            gun_mount.fired(
                true, fire_record(pod->record, aim, input.run, dt, pod->mirror));
        }
    }
}

void WeaponSystem::tick_on_foot(const WeaponInput& input,
                                const Shooter& shooter, float dt) {
    if (input.select >= 0 && inventory_.select(input.select)) {
        if (sounds != nullptr) {
            sounds->play_2d(
                table().weapons[static_cast<std::size_t>(inventory_.primary())]
                    .select_sound,
                -8.0f);
        }
    }

    if (input.group >= 0 && inventory_.select_group(input.group)) {
        if (sounds != nullptr) {
            sounds->play_2d(
                table().weapons[static_cast<std::size_t>(inventory_.primary())]
                    .select_sound,
                -8.0f);
        }
    }

    if (input.cycle != 0 && inventory_.cycle(input.cycle)) {
        if (sounds != nullptr) {
            sounds->play_2d(
                table().weapons[static_cast<std::size_t>(inventory_.primary())]
                    .select_sound,
                -8.0f);
        }
    }

    if (input.select_thrown >= 0 && inventory_.select_thrown(input.select_thrown)) {
        if (sounds != nullptr) {
            sounds->play_2d(9, -8.0f);
        }
    }

    if (input.cycle_thrown && inventory_.cycle_thrown()) {
        if (sounds != nullptr) {
            sounds->play_2d(9, -8.0f);
        }
    }

    if (!input.run) {
        for (Projectile& p : projectiles_) {
            p.followed = false;
        }
    }

    if (input.fire) {
        moon_shot(fire(shooter, input.run, dt), shooter);
    }

    if (input.throw_item) {
        throw_item(shooter, dt);
    }
}

void WeaponSystem::moon_shot(FireResult result, const Shooter& s) {
    if (result != FireResult::Fired || moon == nullptr || !moon->shown()) {
        return;
    }

    const Basis b = basis(s.yaw, s.pitch);
    retroeng::Vec3 point;
    retroeng::Vec3 normal;
    int owner = -1;
    Damageable* target = nullptr;
    if (trace(s.eye, b.forward, aim_reach, point, normal, owner, target)) {
        return;
    }

    moon->shoot(b.forward, b.right, b.up);
}

Basis WeaponSystem::basis(float yaw, float pitch) {
    Basis b;
    b.forward = retroeng::Vec3{-std::sin(yaw) * std::cos(pitch), std::sin(pitch),
                               -std::cos(yaw) * std::cos(pitch)};
    b.right = retroeng::Vec3{std::cos(yaw), 0.0f, -std::sin(yaw)};
    b.up = retroeng::cross(b.right, b.forward);
    return b;
}

retroeng::Vec3 WeaponSystem::muzzle_point(const Shooter& s,
                                          const retroeng::Vec3& offset,
                                          float dt) {
    const Basis b = basis(s.yaw, s.pitch);
    const float lead =
        std::max(retroeng::dot(s.velocity, b.forward), 0.0f) * dt;
    return s.eye + b.right * offset.x - b.up * offset.y +
           b.forward * (muzzle_ahead + offset.z + lead);
}

FireResult WeaponSystem::fire(const Shooter& s, bool run, float dt) {
    const FireResult result = fire_record(inventory_.primary(), s, run, dt);

    // 0x126656: a steered rocket just launched takes the pick as its target
    // (0x12543b).
    const AmmoRecord* ammo = table().ammo_of(
        table().weapons[static_cast<std::size_t>(inventory_.primary())]);
    if (result == FireResult::Fired && lock_ != nullptr && ammo != nullptr &&
        ammo->steered() && !projectiles_.empty()) {
        projectiles_.back().target = lock_;
    }

    return result;
}

Damageable* WeaponSystem::pick(const Shooter& s) const {
    const AmmoRecord* ammo = table().ammo_of(
        table().weapons[static_cast<std::size_t>(inventory_.primary())]);
    if (ammo == nullptr || !ammo->steered() || rocket_eye()) {
        return nullptr;
    }

    const Basis b = basis(s.yaw, s.pitch);
    retroeng::Vec3 point;
    retroeng::Vec3 normal;
    int owner = -1;
    Damageable* target = nullptr;
    if (!trace(s.eye, b.forward, aim_reach, point, normal, owner, target) ||
        target == nullptr) {
        return nullptr;
    }

    // The whole the part belongs to (a robot for its segment).
    return const_cast<Damageable*>(target->body());
}

FireResult WeaponSystem::fire_record(int record, const Shooter& s, bool run,
                                     float dt, bool mirror) {
    if (record < 0 ||
        static_cast<std::size_t>(record) >= table().weapons.size()) {
        return FireResult::NotOwned;
    }

    const WeaponRecord& w = table().weapons[static_cast<std::size_t>(record)];
    const AmmoRecord* ammo = table().ammo_of(w);
    if (ammo == nullptr) {
        return FireResult::NotOwned;
    }

    const FireResult result = inventory_.try_fire(record);
    if (result == FireResult::Dry && sounds != nullptr) {
        sounds->play_2d(w.dry_sound, -6.0f);
    }

    if (result != FireResult::Fired) {
        return result;
    }

    if (sounds != nullptr) {
        sounds->play_2d(table().fire_sound_of(w), -5.0f);
    }

    if (fired) {
        fired(record, false);
    }

    const Basis b = basis(s.yaw, s.pitch);
    const retroeng::Vec3& fwd = b.forward;
    recoil_ = fwd * static_cast<float>(w.recoil);
    const retroeng::Vec3 offset{
        mirror ? -static_cast<float>(w.muzzle_x)
               : static_cast<float>(w.muzzle_x),
        static_cast<float>(w.muzzle_y), static_cast<float>(w.muzzle_z)};
    const retroeng::Vec3 muzzle = muzzle_point(s, offset, dt);
    const bool zero_offset = offset == retroeng::Vec3::zero();
    const retroeng::Vec3 shot_dir =
        zero_offset ? fwd : shot_direction(s.eye, muzzle, fwd, w.aimed());
    tell_shot(record, ammo->family == AmmoFamily::Hitscan ? s.eye : muzzle,
              ammo->family == AmmoFamily::Hitscan ? fwd : shot_dir);

    // The pipe's blow flies too: 500 u/s from its muzzle, as far as its
    // reach (0x123282); no flash.
    if (ammo->is_melee() || record == WeaponTable::pipe) {
        tell_shot(record, s.eye, fwd);
        launch(w, *ammo, muzzle, shot_dir * static_cast<float>(w.speed), false);
        return result;
    }

    const retroeng::Vec3 flash_at =
        zero_offset ? muzzle_point(s, flash_at_gun, dt) : muzzle;
    // The player's own flash: its light (WeaponRenderer::draws_sprite).
    flash(own_flash_at(s.eye, flash_at, shot_dir), record == 4 ? 26.0f : 18.0f,
          *ammo, EffectKind::OwnFlash);

    // Every shot flies, bullets too (0x1261b1 -> 0x122f64), at +0x18.
    launch(w, *ammo, muzzle, shot_dir * static_cast<float>(w.speed),
           run && ammo->follow_camera());

    return result;
}

FireResult WeaponSystem::throw_item(const Shooter& s, float dt) {
    const FireResult result = inventory_.try_throw();
    if (result != FireResult::Fired) {
        return result;
    }

    const int thrown = inventory_.thrown();
    if (thrown < 0 ||
        static_cast<std::size_t>(thrown) >= table().weapons.size()) {
        return FireResult::NotOwned;
    }

    const WeaponRecord& w = table().weapons[static_cast<std::size_t>(thrown)];
    const AmmoRecord* ammo = table().ammo_of(w);
    if (ammo == nullptr) {
        return FireResult::NotOwned;
    }

    if (fired) {
        fired(thrown, true);
    }

    // DOS 0x1263cc: forward - half the body's down (0x38d88). It sets the
    // recoil too, to its record's +0x20 (0 for every thrown item).
    const Basis b = basis(s.yaw, s.pitch);
    recoil_ = b.forward * static_cast<float>(w.recoil);
    const retroeng::Vec3 way = retroeng::normalize(b.forward + b.up * 0.5f);
    const retroeng::Vec3 muzzle = muzzle_point(
        s, retroeng::Vec3{static_cast<float>(w.muzzle_x),
                          static_cast<float>(w.muzzle_y),
                          static_cast<float>(w.muzzle_z)},
        dt);
    if (sounds != nullptr) {
        sounds->play_2d(table().fire_sound_of(w), -5.0f);
    }

    tell_shot(thrown, muzzle, way);

    launch(w, *ammo, muzzle, way * static_cast<float>(w.speed), false);
    return result;
}

bool WeaponSystem::remote_fire(int record, const retroeng::Vec3& from,
                               retroeng::Vec3 dir, Damageable* shooter) {
    if (record < 0 ||
        static_cast<std::size_t>(record) >= table().weapons.size()) {
        return false;
    }

    const WeaponRecord& w = table().weapons[static_cast<std::size_t>(record)];
    const AmmoRecord* ammo = table().ammo_of(w);
    if (ammo == nullptr || !std::isfinite(dir.x) || !std::isfinite(dir.y) ||
        !std::isfinite(dir.z) || dir.length_squared() < 1e-6f) {
        return false;
    }

    dir = retroeng::normalize(dir);
    if (sounds != nullptr) {
        sounds->play_3d(table().fire_sound_of(w), from, -6.0f);
    }

    if (ammo->is_melee() || record == WeaponTable::pipe) {
        return true;
    }

    if (ammo->family == AmmoFamily::Hitscan) {
        flash(from + dir * (muzzle_ahead + flash_at_gun.z + 70.0f),
              record == 4 ? 26.0f : 18.0f, *ammo);
        retroeng::Vec3 at;
        retroeng::Vec3 normal;
        int owner = -1;
        Damageable* target = nullptr;
        if (trace(from, dir, hitscan_reach, at, normal, owner, target, shooter,
                  true) &&
            target != player) {
            add_effect(ammo->impact_bank, at + normal, puff_radius, nullptr,
                       EffectKind::Impact, 1.0f,
                       static_cast<float>(ammo->effect_size) / dos_scale_unit);
            puff(at, normal, dir, *ammo);
            spawn_pieces(*ammo, at + normal, dir, normal);
        }

        return true;
    }

    flash(from + dir * 70.0f, 18.0f, *ammo);
    Projectile p(w, *ammo);
    p.position = from;
    p.velocity = dir * static_cast<float>(w.speed);
    p.fall = static_cast<float>(w.lift);
    p.source = shooter;
    p.harmless = true;
    projectiles_.push_back(p);
    return true;
}

retroeng::Vec3 WeaponSystem::own_flash_at(const retroeng::Vec3& eye,
                                          const retroeng::Vec3& gun,
                                          const retroeng::Vec3& dir) const {
    // Just ahead of the gun, pulled back out of a wall in front of it: 70
    // units down the shot its light sat inside props (#80).
    const retroeng::Vec3 at = gun + dir * own_flash_ahead;
    const retroeng::Vec3 to = at - eye;
    const float d = to.length();
    retroeng::physics::Hit hit;
    if (d < 1.0f || !world_->raycast(eye, to / d, d, hit)) {
        return at;
    }

    const float back =
        std::min(own_flash_pullback, retroeng::distance(eye, hit.point));
    return hit.point - (to / d) * back;
}

retroeng::Vec3 WeaponSystem::shot_direction(const retroeng::Vec3& eye,
                                            const retroeng::Vec3& muzzle,
                                            const retroeng::Vec3& fwd,
                                            bool aimed) const {
    // DOS aims at whatever is drawn under the crosshair, a robot too
    // (0x125bef): the world and the robots' parts, not the player (#92).
    retroeng::Vec3 point;
    retroeng::Vec3 normal;
    int owner = -1;
    Damageable* target = nullptr;
    if (!aimed ||
        !trace(eye, fwd, aim_reach, point, normal, owner, target, player)) {
        return fwd;
    }

    const retroeng::Vec3 to = point - muzzle;
    return retroeng::dot(to, fwd) < 1.0f ? fwd : retroeng::normalize(to);
}

bool WeaponSystem::trace(const retroeng::Vec3& origin,
                         const retroeng::Vec3& dir, float reach,
                         retroeng::Vec3& point, retroeng::Vec3& normal,
                         int& owner, Damageable*& target, Damageable* ignore,
                         bool hostile) const {
    point = origin + dir * reach;
    normal = -dir;
    owner = -1;
    target = nullptr;
    bool found = false;

    retroeng::physics::Hit hit;
    if (world_->raycast(origin, dir, reach, hit)) {
        point = hit.point;
        normal = hit.normal;
        owner = hit.owner;
        reach = hit.time;
        found = true;
        target = owner >= 0 ? targets_->by_owner(owner) : nullptr;
        if (target == ignore) {
            target = nullptr;
        }
    }

    float sphere_distance = reach;
    if (Damageable* sphere =
            targets_->ray_spheres(origin, dir, reach, sphere_distance, ignore)) {
        point = origin + dir * sphere_distance;
        normal = sphere->hit_normal(origin, dir, reach);
        owner = -1;
        target = sphere;
        found = true;
        reach = sphere_distance;
    }

    float player_distance = 0.0f;
    if (hostile && player != nullptr && player->alive() &&
        ray_player(*player, origin, dir, player_distance) &&
        player_distance <= reach) {
        point = origin + dir * player_distance;
        normal = -dir;
        owner = -1;
        target = player;
        found = true;
    }

    return found;
}

bool WeaponSystem::ray_player(const Damageable& player,
                              const retroeng::Vec3& origin,
                              const retroeng::Vec3& dir, float& distance) {
    constexpr float unbounded = 3.0e38f;
    if (player.radius() > 0.0f) {
        return player.ray(origin, dir, unbounded, distance);
    }

    // The eye 75 over the feet (less a crouch), the centre half the body.
    const float sunk = player.crouch();
    const retroeng::Vec3 eye =
        player.centre() +
        retroeng::Vec3{0.0f,
                       player::PlayerController::eye_height - sunk -
                           player::PlayerController::body_height / 2.0f,
                       0.0f};
    std::array<float, 3> drops = body_drops;
    if (sunk > 0.0f) {
        const float low = player::PlayerController::eye_height - sunk -
                          crouch_drop_cut;
        drops[1] = low / 2.0f;
        drops[2] = low;
    }

    distance = unbounded;
    for (const float drop : drops) {
        float d = 0.0f;
        if (DamageTargets::ray_sphere(origin, dir,
                                      eye - retroeng::Vec3{0.0f, drop, 0.0f},
                                      body_radius, d) &&
            d < distance) {
            distance = d;
        }
    }

    return distance < unbounded;
}

void WeaponSystem::bullet_hit(const Projectile& p, const retroeng::Vec3& at,
                              const retroeng::Vec3& normal, Damageable* target,
                              int owner) {
    const AmmoRecord& ammo = p.ammo();
    const WeaponRecord& w = p.weapon();
    const retroeng::Vec3 dir = retroeng::normalize(p.velocity);
    if (ammo.is_melee()) {
        // The pipe's blow sounds (ammo +0x20, PIPEHIT1) wherever it lands.
        if (sounds != nullptr) {
            sounds->play_3d(ammo.impact_sound, at, -3.0f);
        }

        if (target != nullptr) {
            strike(*target, ammo.strength(), DamageKind::Melee, at, w, owner);
        } else {
            report(ShotReport{w.index, "clang", at, owner, nullptr, 0.0f});
        }
        return;
    }

    if (target != nullptr) {
        strike(*target, ammo.strength(), DamageKind::Direct, at, w, owner);
    } else {
        report(ShotReport{w.index, "wall", at, owner, nullptr, 0.0f});
    }

    // The puff on a machine too, on anything but the soldier.
    if (target == nullptr || target != player) {
        add_effect(ammo.impact_bank, at + normal, puff_radius, nullptr,
                   EffectKind::Impact, 1.0f,
                   static_cast<float>(ammo.effect_size) / dos_scale_unit);
        puff(at, normal, dir, ammo);
    }

    spawn_pieces(ammo, at + normal, dir, normal);
    if (ammo.blasts()) {
        // The blast 50 back along the flight (0x123433).
        queue_blast(Blast::placement(at, p.velocity, ground), ammo.strength(),
                    w.index);
    }
}

void WeaponSystem::enemy_fire(Damageable& source, const AmmoRecord& ammo,
                              const retroeng::Vec3& muzzle,
                              const retroeng::Vec3& dir, float speed,
                              EffectKind flash_kind) {
    if (sounds != nullptr) {
        sounds->play_3d(ammo.fire_sound, muzzle, -7.0f);
    }

    flash(muzzle, 30.0f, ammo, flash_kind);
    // A robot's bullet flies as the soldier's do (0x122f64).
    const bool bullet = ammo.family == AmmoFamily::Hitscan;
    Projectile p(robot_weapon, ammo);
    p.position = muzzle;
    p.velocity = dir * (bullet && speed <= 0.0f ? bullet_speed : speed);
    p.source = &source;
    projectiles_.push_back(p);
}

void WeaponSystem::enemy_drop(Damageable& source, const AmmoRecord& ammo,
                              const retroeng::Vec3& at,
                              const retroeng::Vec3& velocity, float fall) {
    if (sounds != nullptr) {
        sounds->play_3d(ammo.fire_sound, at, -7.0f);
    }

    Projectile p(robot_weapon, ammo);
    p.position = at;
    p.velocity = velocity;
    p.fall = fall;
    p.source = &source;
    projectiles_.push_back(p);
}

void WeaponSystem::launch(const WeaponRecord& w, const AmmoRecord& ammo,
                          const retroeng::Vec3& from,
                          const retroeng::Vec3& velocity, bool follow) {
    Projectile p(w, ammo);
    p.position = from;
    p.velocity = velocity;
    // The record's +0x1c is the shot's fall (0x1261b1, 0x1263cc).
    p.fall = static_cast<float>(w.lift);
    p.followed = follow;
    projectiles_.push_back(p);
}

void WeaponSystem::step_projectiles(float dt) {
    // By index, the count read once: a hit's consequences (a target that fires
    // back, an act that clears the level's shots) may add to or empty the list
    // while it is walked. A shot added here flies from the next tick.
    //
    // The shot is worked on as a copy and written back, because those
    // consequences can reallocate the vector under the reference.
    const std::size_t count = projectiles_.size();
    for (std::size_t i = 0; i < count && i < projectiles_.size(); ++i) {
        Projectile p = projectiles_[i];
        if (p.done) {
            continue;
        }

        if (p.fuse) {
            burn_fuse(p, *p.fuse - dt);
            if (i < projectiles_.size()) {
                projectiles_[i] = p;
            }

            continue;
        }

        p.age += dt;
        if (!p.launched) {
            p.launched = p.position;
        }

        // Every shot runs out quietly at its range (0x12311f): a lobbed body
        // has no fuse, ammo +0x18 is only its explosion's light (0x1234b1).
        // The pipe's blow ends at its reach (+0x24), a swing at the air.
        const float range = p.ammo().is_melee()
                                ? static_cast<float>(p.ammo().reach)
                                : Projectile::flight_range;
        if (Projectile::spent(*p.launched, p.position, p.age, range)) {
            if (p.ammo().is_melee()) {
                report(ShotReport{p.weapon().index, "swing", p.position, -1,
                                  nullptr, 0.0f});
            }

            p.done = true;
            if (i < projectiles_.size()) {
                projectiles_[i] = p;
            }

            continue;
        }

        if (p.lobbed()) {
            p.velocity -= retroeng::Vec3::unit_y() * (p.fall * dt);
        }

        if (p.target != nullptr) {
            p.velocity = Projectile::steer(p.position, p.velocity,
                                           p.target->blast_origin(), dt);
        }

        const retroeng::Vec3 motion = p.velocity * dt;
        const float length = motion.length();
        if (length < 1e-6f) {
            if (i < projectiles_.size()) {
                projectiles_[i] = p;
            }

            continue;
        }

        const retroeng::Vec3 dir = motion / length;
        retroeng::Vec3 at;
        retroeng::Vec3 normal;
        int owner = -1;
        Damageable* target = nullptr;
        Damageable* ignore = p.source != nullptr ? p.source : player;
        if (!trace(p.position, dir, length, at, normal, owner, target, ignore,
                   p.source != nullptr || p.harmless)) {
            p.position += motion;
            if (i < projectiles_.size()) {
                projectiles_[i] = p;
            }

            continue;
        }

        if (p.ammo().family == AmmoFamily::Hitscan && !p.harmless) {
            bullet_hit(p, at, normal, target, owner);
            p.done = true;
            if (i < projectiles_.size()) {
                projectiles_[i] = p;
            }

            continue;
        }

        if (target == nullptr && p.lobbed() && p.ammo().bounces()) {
            retroeng::Vec3 bounced;
            if (Projectile::bounce(p.velocity, normal, bounced) ==
                Projectile::BounceOutcome::Bounce) {
                p.velocity = bounced;
                p.position = at + normal * 2.0f;
                ++p.bounces;
                if (sounds != nullptr) {
                    sounds->play_3d(bounce_sound, p.position);
                }

                report(ShotReport{p.weapon().index, "bounce", at, owner,
                                  nullptr, 0.0f});
                if (i < projectiles_.size()) {
                    projectiles_[i] = p;
                }

                continue;
            }
        }

        if (p.ammo().index == satchel_ammo) {
            plant(p, at, normal);
            if (i < projectiles_.size()) {
                projectiles_[i] = p;
            }

            continue;
        }

        detonate(p, at, normal, target, owner,
                 Blast::placement(at, p.velocity, ground));
        p.done = true;
        if (i < projectiles_.size()) {
            projectiles_[i] = p;
        }
    }

    projectiles_.erase(
        std::remove_if(projectiles_.begin(), projectiles_.end(),
                       [](const Projectile& p) { return p.done; }),
        projectiles_.end());
}

void WeaponSystem::queue_blast(const retroeng::Vec3& at, float strength,
                               int weapon) {
    queued_.push_back(QueuedBlast{at, strength, weapon, blast_delay});
}

void WeaponSystem::step_blasts(float dt) {
    // By index on a copy: a blast's consequences may queue more or clear
    // the list.
    for (std::size_t i = 0; i < queued_.size();) {
        queued_[i].wait -= dt;
        if (queued_[i].wait > 0.0f) {
            ++i;
            continue;
        }

        const QueuedBlast due = queued_[i];
        queued_.erase(queued_.begin() + static_cast<std::ptrdiff_t>(i));
        blast_at(due.at, due.strength, nullptr, due.weapon);
    }
}

void WeaponSystem::plant(Projectile& p, const retroeng::Vec3& at,
                         const retroeng::Vec3& normal) {
    // Its explosion is placed now, 50 back along the fall (issue #36: the log
    // tells where).
    const retroeng::Vec3 burst = Blast::placement(at, p.velocity, ground);
    p.burst = burst;
    char line[192];
    std::snprintf(line, sizeof line,
                  "satchel landed %.1f,%.1f,%.1f velocity %.1f,%.1f,%.1f burst "
                  "at %.1f,%.1f,%.1f",
                  at.x, at.y, at.z, p.velocity.x, p.velocity.y, p.velocity.z,
                  burst.x, burst.y, burst.z);
    retroeng::Log::info("Weapons", line);
    p.position = at + normal * 2.0f;
    p.velocity = retroeng::Vec3::zero();
    p.fuse = satchel_fuse;
}

void WeaponSystem::burn_fuse(Projectile& p, float left) {
    p.fuse = left;
    if (left > 0.0f) {
        return;
    }

    detonate(p, p.position, retroeng::Vec3::unit_y(), nullptr, -1, p.burst);
    p.done = true;
}

void WeaponSystem::detonate(Projectile& p, const retroeng::Vec3& at,
                            const retroeng::Vec3& normal, Damageable* target,
                            int owner,
                            const std::optional<retroeng::Vec3>& blast_at_) {
    const AmmoRecord& ammo = p.ammo();
    if (p.harmless) {
        // Somebody else's shot (remote_fire): its bang and its fire, the
        // damage was theirs to report.
    } else if (target != nullptr) {
        strike(*target, ammo.strength(), DamageKind::Direct, at, p.weapon(),
               owner);
    } else {
        report(ShotReport{p.weapon().index, p.lobbed() ? "burst" : "impact", at,
                          owner, nullptr, 0.0f});
    }

    if (ammo.blasts() && !p.harmless) {
        queue_blast(blast_at_ ? *blast_at_ : at + normal * 2.0f,
                    ammo.strength(), p.weapon().index);
    }

    if (sounds != nullptr) {
        sounds->play_3d(ammo.impact_sound, at, p.lobbed() ? -1.0f : -2.0f);
    }

    const float radius =
        p.lobbed()
            ? lobbed_burst_radius
            : std::max((ammo.blasts() ? static_cast<float>(ammo.effect_size)
                                      : 0.0f) *
                           0.6f,
                       45.0f);
    const bool burst = p.lobbed() || ammo.blasts();
    // The soldier's own shot: no robot's source, not another player's.
    const EffectOwner by = p.source == nullptr && !p.harmless
                               ? EffectOwner::Soldier
                               : EffectOwner::Other;
    add_effect(ammo.impact_bank, at + normal * 2.0f, radius, &ammo,
               burst ? EffectKind::Explosion : EffectKind::Impact,
               p.lobbed()
                   ? lobbed_cloud_scale
                   : ammo.blasts() ? rocket_cloud_scale : 1.0f,
               0.0f, by);
    if (!burst && target == nullptr) {
        // A laser's or a robot's bolt on a wall: the enhanced look's dust
        // there, as a bullet's.
        puff(at, normal,
             p.velocity.length_squared() > 1e-6f ? retroeng::normalize(p.velocity)
                                                 : -normal,
             ammo);
    }

    if (!p.lobbed() && ammo.family == AmmoFamily::Bolt &&
        impacts_.size() < static_cast<std::size_t>(ImpactFlash::max_kept)) {
        impacts_.push_back(ImpactFlash{at + normal * ImpactFlash::lift, &ammo,
                                       p.source != nullptr, 0.0f});
    }

    spawn_pieces(ammo, at + normal * 2.0f, p.velocity, normal);
}

void WeaponSystem::puff(const retroeng::Vec3& at,
                        const retroeng::Vec3& normal,
                        const retroeng::Vec3& incoming,
                        const AmmoRecord& ammo) {
    if (puffs_.size() >= static_cast<std::size_t>(BulletPuff::max_kept)) {
        puffs_.erase(puffs_.begin());
    }

    const retroeng::Vec3 n =
        normal.length_squared() > 1e-12f ? retroeng::normalize(normal)
                                         : -incoming;
    BulletPuff p;
    p.at = at + n * 2.0f;
    p.normal = n;
    p.incoming = incoming;
    p.metal = metal_world;
    p.seed = puff_seed_++;
    p.scale = std::clamp(std::sqrt(std::max(ammo.strength(), 1.0f) / 20.0f),
                         0.8f, 2.2f);
    puffs_.push_back(p);
}

void WeaponSystem::spawn_pieces(const AmmoRecord& ammo,
                                const retroeng::Vec3& at,
                                const retroeng::Vec3& incoming,
                                const retroeng::Vec3& normal) {
    if (ammo.pieces > 0) {
        pieces.spawn(ammo.pieces, ammo.piece_type, at, incoming, normal);
    }
}

void WeaponSystem::strike(Damageable& target, float points, DamageKind kind,
                          const retroeng::Vec3& at, const WeaponRecord& w,
                          int owner) {
    const float dealt =
        points * (static_cast<Damageable*>(&target) == player ? damage_to_player
                                                              : damage_to_enemies);
    target.take_damage(Damage{dealt, kind, at, true});
    report(ShotReport{w.index,
                      kind == DamageKind::Melee ? "melee" : "hit", at, owner,
                      &target, dealt});
}

void WeaponSystem::blast_at(
    const retroeng::Vec3& at, float strength, Damageable* except, int weapon,
    const std::function<bool(Damageable&)>& spare,
    const BlastFalloff& falloff) {
    // A snapshot: a target the blast kills can leave the list (a crate breaks,
    // a robot's death spawns or retires others) while the blast is still
    // walking it.
    std::vector<Damageable*> all = targets_->all();
    all.push_back(player);
    for (Damageable* t : all) {
        if (t == nullptr || t == except || !t->alive() ||
            (spare && spare(*t))) {
            continue;
        }

        const float d = retroeng::distance(t->blast_origin(), at);
        if (!falloff && d > Blast::reach(strength, t->blast_pad())) {
            continue;
        }

        const float points = falloff ? falloff(d, t->blast_pad())
                                     : Blast::damage(strength, d, t->blast_pad());
        if (points <= 0.0f || !line_clear(at, *t)) {
            continue;
        }

        t->take_damage(Damage{points, DamageKind::Blast, at, false});
        report(ShotReport{weapon, t == player ? "blast-self" : "blast",
                          t->centre(), targets_->owner_of(t), t, points});
    }
}

bool WeaponSystem::line_clear(const retroeng::Vec3& at,
                              const Damageable& target) const {
    const retroeng::Vec3 to = target.centre() - at;
    const float d = to.length();
    retroeng::physics::Hit hit;
    if (d < 1.0f || !world_->raycast(at, to / d, d - 1.0f, hit)) {
        return true;
    }

    return hit.owner >= 0 && hit.owner == targets_->owner_of(&target);
}

void WeaponSystem::flash(const retroeng::Vec3& at, float size,
                         const AmmoRecord& ammo, EffectKind kind) {
    if (retroeng::distance(at, eye_) < 1.0f) {
        return;
    }

    Effect e;
    e.bank = flash_bank;
    e.position = at;
    e.size = size;
    e.life = flash_life;
    e.ammo = &ammo;
    e.kind = kind;
    effects_.push_back(e);
}

void WeaponSystem::explosion(const retroeng::Vec3& at, int bank, float radius,
                             float dos_scale) {
    add_effect(bank, at, radius, nullptr, EffectKind::Explosion, 1.0f,
               dos_scale);
}

void WeaponSystem::warp(const retroeng::Vec3& at, int bank, float radius,
                        float dos_scale) {
    add_effect(bank, at, radius, nullptr, EffectKind::Warp, 1.0f, dos_scale);
}

void WeaponSystem::add_effect(int bank, retroeng::Vec3 at, float radius,
                              const AmmoRecord* ammo, EffectKind kind,
                              float cloud_scale, float dos_scale,
                              EffectOwner owner) {
    if (bank <= 0) {
        return;
    }

    if (kind == EffectKind::Explosion) {
        if (blasts_.size() >= static_cast<std::size_t>(BlastCloud::max_kept)) {
            blasts_.erase(blasts_.begin());
        }

        BlastCloud cloud;
        cloud.at = at;
        cloud.radius = std::max(radius * cloud_scale, 40.0f);
        cloud.seed = puff_seed_++;
        blasts_.push_back(cloud);
    }

    // Too near the eye: pushed out to near_min along its way from the eye.
    float dist = retroeng::distance(eye_, at);
    if (dist < near_min) {
        constexpr float on_eye = 1e-3f;
        const retroeng::Vec3 way =
            dist > on_eye ? (at - eye_) / dist : retroeng::Vec3::unit_y();
        at = eye_ + way * near_min;
        dist = near_min;
    }

    radius = std::min(std::max(radius, 60.0f), dist * near_size_ratio);
    const int frames = std::max(1, effect_frames ? effect_frames(bank) : 8);
    Effect e;
    e.bank = bank;
    e.position = at;
    e.size = radius * 2.0f;
    e.dos_scale = dos_scale;
    e.life = static_cast<float>(frames) / Effect::fps;
    e.animated = true;
    e.ammo = ammo;
    e.kind = kind;
    e.owner = owner;
    effects_.push_back(e);
}

void WeaponSystem::report(const ShotReport& r) const {
    if (reported) {
        reported(r);
    }
    if (report_heard) {
        report_heard(r);
    }
}

void WeaponSystem::tell_shot(int record, const retroeng::Vec3& from,
                             const retroeng::Vec3& dir) const {
    if (shot) {
        shot(record, from, dir);
    }
    if (shot_heard) {
        shot_heard(from);
    }
}

void WeaponSystem::clear() {
    recoil_ = retroeng::Vec3::zero();
    projectiles_.clear();
    queued_.clear();
    effects_.clear();
    impacts_.clear();
    puffs_.clear();
    blasts_.clear();
    pieces.clear();
}

}  // namespace skynet::weapons
