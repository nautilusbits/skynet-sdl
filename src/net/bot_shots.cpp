#include "net/bot_shots.h"

#include <cmath>
#include <cstddef>

#include "gameplay/weapons/damage.h"
#include "gameplay/weapons/projectile.h"
#include "gameplay/weapons/weapon_system.h"
#include "net/dm_avatar.h"

namespace skynet::net {

namespace {

std::optional<float> ray_sphere(const Vec3& origin, const Vec3& dir,
                                const Vec3& centre, float radius) {
    const Vec3 oc = origin - centre;
    const float b = retroeng::dot(oc, dir);
    const float q = oc.length_squared() - radius * radius;
    const float disc = b * b - q;
    if (disc < 0.0f) {
        return std::nullopt;
    }

    const float root = std::sqrt(disc);
    float t = -b - root;
    if (t < 0.0f) {
        t = -b + root;
    }

    return t >= 0.0f ? std::optional<float>(t) : std::nullopt;
}

}  // namespace

void BotShots::fire(DmServer& server, BotOutput& output, int weapon,
                    const weapons::AmmoRecord& ammo, const Vec3& from,
                    const Vec3& dir) {
    if (ammo.family == weapons::AmmoFamily::Hitscan) {
        hitscan(server, output, weapon, ammo, from, dir);
        return;
    }

    // A bolt or a shell: it flies (WeaponSystem::fire_record's launch: the
    // record's speed along the shot, falling at its +0x1c) and strikes when it
    // gets there.
    const weapons::WeaponRecord& record =
        self_.table.weapons[static_cast<std::size_t>(weapon)];
    in_flight_.push_back(Shot{weapon, &ammo, from, from,
                              dir * static_cast<float>(record.speed)});
}

void BotShots::hitscan(DmServer& server, BotOutput& output, int weapon,
                       const weapons::AmmoRecord& ammo, const Vec3& from,
                       const Vec3& dir) {
    float t = 0.0f;
    const std::optional<int> victim = strike(
        server, from, dir, weapons::WeaponSystem::hitscan_reach, t);
    if (victim.has_value()) {
        hit(output, *victim, ammo.strength(), weapon);
    }

    if (ammo.blasts() && t < weapons::WeaponSystem::hitscan_reach) {
        // The shotgun: DOS's radial blast where the shot landed, over
        // everybody but the one it struck.
        blast(server, output, from + dir * (t - 2.0f), ammo.strength(), victim,
              weapon);
    }
}

void BotShots::hit(BotOutput& output, int victim, float points, int weapon) {
    hits_++;
    output.hit(self_.id, victim, points, weapon);
}

void BotShots::step(float dt, DmServer& server, BotOutput& output) {
    for (int i = static_cast<int>(in_flight_.size()) - 1; i >= 0; i--) {
        Shot& shot = in_flight_[static_cast<std::size_t>(i)];
        shot.age += dt;
        const bool lobbed =
            shot.ammo->family == weapons::AmmoFamily::Gravity;
        if (lobbed ? shot.age >= shot.ammo->life()
                   : weapons::Projectile::spent(shot.launched, shot.position,
                                                shot.age)) {
            if (lobbed && shot.ammo->blasts()) {
                blast(server, output, shot.position, shot.ammo->strength(),
                         std::nullopt, shot.weapon);
            }

            in_flight_.erase(in_flight_.begin() + i);
            continue;
        }

        if (lobbed) {
            const float fall = static_cast<float>(
                self_.table.weapons[static_cast<std::size_t>(shot.weapon)]
                    .lift);
            shot.velocity -= Vec3{0.0f, fall * dt, 0.0f};
        }

        const Vec3 motion = shot.velocity * dt;
        const float len = motion.length();
        if (len < 1e-6f) {
            continue;
        }

        const Vec3 dir = motion / len;
        float t = 0.0f;
        const std::optional<int> victim =
            strike(server, shot.position, dir, len, t);
        if (!victim.has_value() && t >= len) {
            shot.position += motion;
            continue;
        }

        const Vec3 at = shot.position + dir * t;
        retroeng::physics::Hit wall;
        Vec3 bounced;
        if (!victim.has_value() && lobbed && shot.ammo->bounces() &&
            self_.world.raycast(shot.position, dir, len, wall) &&
            weapons::Projectile::bounce(shot.velocity, wall.normal, bounced) ==
                weapons::Projectile::BounceOutcome::Bounce) {
            shot.velocity = bounced;
            shot.position = wall.point + wall.normal * 2.0f;
            continue;
        }

        if (victim.has_value()) {
            hit(output, *victim, shot.ammo->strength(), shot.weapon);
        }

        if (shot.ammo->blasts()) {
            blast(server, output, at - dir * 2.0f, shot.ammo->strength(),
                     victim, shot.weapon);
        }

        in_flight_.erase(in_flight_.begin() + i);
    }
}

void BotShots::blast(DmServer& server, BotOutput& output, const Vec3& at,
                     float strength, std::optional<int> except, int weapon) {
    output.blast(self_.id, at);
    const float reach = Blast::reach(strength);
    // The output may be the server itself (DmBots), so the roster is taken
    // first, as the C# copy is.
    std::vector<int> ids;
    ids.reserve(server.players().size());
    for (const auto& entry : server.players()) {
        ids.push_back(entry.first);
    }

    for (const int player_id : ids) {
        const auto found = server.players().find(player_id);
        if (found == server.players().end()) {
            continue;
        }

        const DmPlayer& player = found->second;
        if (!player.alive ||
            (except.has_value() && player.id == *except)) {
            continue;
        }

        const Vec3 centre =
            player.id == self_.id
                ? self_.body.position +
                      Vec3{0.0f, DmAvatar::height / 2.0f, 0.0f}
                : centre_of(server, player);
        const float d = (centre - at).length();
        const float points = d <= reach ? Blast::damage(strength, d) : 0.0f;
        if (points <= 0.0f || !self_.can_see(at, centre)) {
            continue;
        }

        if (player.id == self_.id) {
            output.self_hit(self_.id, points, weapon);
        } else {
            output.hit(self_.id, player.id, points, weapon);
        }
    }
}

Vec3 BotShots::centre_of(DmServer& server, const DmPlayer& player) {
    const DmVehicle* vehicle = server.vehicle_of(player.id);
    return player.position +
           Vec3{0.0f,
                vehicle != nullptr
                    ? DmAvatar::vehicle_radius(vehicle->kind)
                    : DmAvatar::height / 2.0f,
                0.0f};
}

std::optional<int> BotShots::strike(DmServer& server, const Vec3& from,
                                    const Vec3& dir, float reach, float& t) {
    retroeng::physics::Hit hit;
    const float wall =
        self_.world.raycast(from, dir, reach, hit) ? hit.time : reach;
    std::optional<int> best_id;
    float best_t = wall;
    for (const auto& entry : server.players()) {
        const DmPlayer& player = entry.second;
        if (entry.first == self_.id || !player.alive) {
            continue;
        }

        // A driver is struck as the vehicle, as the avatars are on every
        // machine.
        const DmVehicle* vehicle = server.vehicle_of(entry.first);
        const float r =
            vehicle != nullptr ? DmAvatar::vehicle_radius(vehicle->kind)
                               : DmAvatar::hit_radius;
        const Vec3 c =
            player.position +
            Vec3{0.0f,
                 vehicle != nullptr ? r : DmAvatar::height / 2.0f, 0.0f};
        const std::optional<float> d = ray_sphere(from, dir, c, r);
        if (d.has_value() && *d < best_t) {
            best_t = *d;
            best_id = entry.first;
        }
    }

    t = best_t;
    return best_id;
}

}  // namespace skynet::net
