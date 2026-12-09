#include "net/bot_gun.h"

#include <algorithm>
#include <cmath>
#include <cstddef>

#include "gameplay/player/player_controller.h"
#include "net/bot_math.h"

namespace skynet::net {

namespace {

using bot_math::pi;
using bot_math::tau;
using bot_math::wrap_angle;

}  // namespace

const float BotGun::fire_cone = 12.0f * pi / 180.0f;

void BotGun::spawn() {
    burst_left_ = 0;
    burst_pause_ = 0.0f;
    fire_cd_ = 0.5f;
}

void BotGun::fade(float dt) { firing_ = std::max(0.0f, firing_ - dt); }

void BotGun::step(float dt, DmServer& server, BotOutput& output,
                  BotSenses& senses, BotDriver& driver) {
    fire_cd_ -= dt;
    const DmPlayer* target = senses.in_sight(server);
    if (target == nullptr || !target->alive) {
        burst_left_ = 0;
        return;
    }

    if (!senses.react(dt)) {
        return;  // still reacting
    }

    if (burst_pause_ > 0.0f) {
        burst_pause_ -= dt;
        return;
    }

    if (fire_cd_ > 0.0f) {
        return;
    }

    // The view (turned by the aim, error and all) must be near the target.
    const Vec3 eye = self_.body.eye_position();
    const Vec3 d = BotSelf::eye_of(target->position) - eye;
    if (std::fabs(wrap_angle(std::atan2(-d.x, -d.z) - self_.body.yaw)) >
            fire_cone ||
        !self_.can_see(eye, BotSelf::eye_of(target->position))) {
        return;
    }

    pull(server, output, senses, driver, eye, d);
}

void BotGun::pull(DmServer& server, BotOutput& output, const BotSenses& senses,
                  BotDriver& driver, const Vec3& eye, const Vec3& to) {
    // Driving: the vehicle's gun, now and then its rockets.
    const int firing_weapon =
        driver.riding() ? driver.gun(to.length()) : self_.weapon;
    const weapons::WeaponRecord& record =
        self_.table.weapons[static_cast<std::size_t>(firing_weapon)];
    if (driver.riding() && !driver.spend(record)) {
        return;  // short of energy
    }

    fire_cd_ = record.cooldown();
    if (burst_left_ <= 0) {
        burst_left_ = 3 + self_.dice.below(4);
    }

    burst_left_--;
    if (burst_left_ <= 0) {
        burst_pause_ = self_.base().burst_pause *
                       self_.dice.range(0.7f, 1.4f);
    }

    // On foot along the view (where the aim put it); a driver's turret
    // straight at the target.
    const Vec3 along =
        driver.riding()
            ? to.normalized()
            : player::PlayerController::direction(self_.body.yaw,
                                                  self_.body.pitch);
    const Vec3 dir =
        spread(along, senses.spread_rad() * self_.dice.range(0.3f, 1.0f));
    const Vec3 from = eye + dir * muzzle_ahead;
    fired_++;
    firing_ = firing_hold;
    output.fire(self_.id, firing_weapon, from, dir);
    const weapons::AmmoRecord* ammo = self_.table.ammo_of(record);
    if (ammo != nullptr) {
        shots_.fire(server, output, firing_weapon, *ammo, from, dir);
    }
}

Vec3 BotGun::spread(const Vec3& dir, float spread_radians) {
    const Vec3 up =
        std::fabs(dir.y) < 0.99f ? Vec3::unit_y() : Vec3::unit_x();
    const Vec3 right = retroeng::cross(dir, up).normalized();
    const Vec3 up2 = retroeng::cross(right, dir);
    const float a = static_cast<float>(self_.dice.unit()) * tau;
    return (dir + right * (std::cos(a) * spread_radians) +
            up2 * (std::sin(a) * spread_radians))
        .normalized();
}

}  // namespace skynet::net
