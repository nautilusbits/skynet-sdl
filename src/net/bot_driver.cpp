#include "net/bot_driver.h"

#include <array>
#include <cmath>
#include <cstddef>
#include <functional>
#include <utility>

#include "gameplay/player/player_start.h"
#include "gameplay/vehicles/hull.h"
#include "gameplay/vehicles/vehicle_guns.h"
#include "net/body_block.h"
#include "net/bot_math.h"
#include "net/bot_shots.h"
#include "net/dm_avatar.h"

namespace skynet::net {

namespace {

using bot_math::flat;

/// Out of the seat below this share of the hull.
constexpr float leave_hull = 0.2f;
/// The target cut off from the vehicle this long gets the driver out (s).
constexpr float cut_off_for = 3.0f;
/// After getting out no boarding for this long (s).
constexpr float reboard_wait = 8.0f;
/// An HK that cannot land in this long lets its driver out anyway (s).
constexpr float land_for = 6.0f;
/// Climbing out: this far to the right of the hull's middle (past its side:
/// the jeep 57, the HK 50) and up.
constexpr float step_aside = 90.0f;
constexpr float step_up = 40.0f;
/// Orbit radius about a target in sight (jeep, HK), its step (rad).
constexpr float jeep_orbit = 700.0f;
constexpr float hk_orbit = 1000.0f;
constexpr float orbit_step = 0.6f;
/// A vehicle left stuck is not sought for this long (s).
constexpr float avoid_stuck_ride = 30.0f;
/// A parked jeep's and HK's reach about its marker (their hulls' half
/// lengths, 0x51F54 / 0x51FFE).
constexpr float parked_jeep = 75.0f;
constexpr float parked_hk = 115.0f;
/// A target on foot this near is rammed (if the skill's chance says so).
constexpr float ram_range = 900.0f;
/// Rockets (the pod) every 3-6 s at a target within this.
constexpr float rocket_range = 2500.0f;
/// A jeep goal this far off the jeep's mesh is out of its reach.
const Vec3 mesh_reach{160.0f, 200.0f, 160.0f};

/// Per skill 0-2: chance to ram, turret swing (rad/s).
constexpr std::array<float, 3> ram_chance{0.0f, 0.4f, 0.8f};
constexpr std::array<float, 3> turret_rates{2.0f, 3.5f, 5.0f};

/// Another player as the jeep's ram sees it (BotBrain's RamTarget): its body
/// sphere, live from the server; a ram's points go out as the bot's hit with
/// the jeep's gun (as a human's ram is reported).
class RamProxy : public Damageable {
public:
    RamProxy(std::function<Vec3()> centre, std::function<float()> radius,
             std::function<bool()> alive, std::function<void(float)> hit)
        : centre_(std::move(centre)),
          radius_(std::move(radius)),
          alive_(std::move(alive)),
          hit_(std::move(hit)) {}

    Vec3 centre() const override { return centre_(); }
    float radius() const override { return radius_(); }
    bool alive() const override { return alive_(); }
    void take_damage(const Damage& damage) override {
        hit_(damage.points);
    }

private:
    std::function<Vec3()> centre_;
    std::function<float()> radius_;
    std::function<bool()> alive_;
    std::function<void(float)> hit_;
};

/// The half width and height a player's body sphere has on foot, as the ram
/// tests it.
float proxy_radius(DmServer& server, int id) {
    const DmVehicle* vehicle = server.vehicle_of(id);
    if (!server.is_alive(id)) {
        return 0.0f;
    }
    return vehicle != nullptr ? DmAvatar::vehicle_radius(vehicle->kind)
                              : DmAvatar::hit_radius;
}

}  // namespace

BotDriver::BotDriver(BotSelf& self, const BotRides& rides)
    : self_(self),
      ride_(self.body, self.world, self.table, rides,
            turret_rates[static_cast<std::size_t>(self.skill)]),
      ram_(self.world, ram_targets_) {
    ride_.set_ram(&ram_);
}

float BotDriver::heading() const {
    return ride_.mode() == missions::VehicleMode::Jeep
               ? ride_.controller().car_yaw
               : self_.body.yaw;
}

PickFrom BotDriver::pick_from() const {
    if (ride_.riding()) {
        return PickFrom::Seat;
    }

    return reboard_t_ <= 0.0f ? PickFrom::Foot : PickFrom::FootNoSeat;
}

void BotDriver::spawn() {
    ride_.leave();
    landing_ = false;
}

void BotDriver::get_in(const DmVehicle& vehicle) {
    self_.body.position = vehicle.position;
    self_.body.velocity = Vec3{0.0f, 0.0f, 0.0f};
    ride_.enter(vehicle.kind, vehicle.yaw);
    seat_key_ = vehicle.key;
    ++boarded_;
    landing_ = false;
    ramming_ = false;
    cut_off_t_ = 0.0f;
}

void BotDriver::get_out(BotAvoids& avoids, double now) {
    const Vec3 at = self_.body.position;
    const float facing = heading();
    const Vec3 right{std::cos(facing), 0.0f, -std::sin(facing)};

    // A vehicle that kept sticking is not taken again soon.
    if (ride_.stuck_long()) {
        avoids.set_vehicle(seat_key_, now + avoid_stuck_ride);
    }

    ride_.leave();
    self_.body.position = PlayerStart::clear(
        self_.world, self_.body.body(),
        at + right * step_aside + Vec3{0.0f, step_up, 0.0f});
    self_.body.velocity = Vec3{0.0f, 0.0f, 0.0f};
    landing_ = false;
    reboard_t_ = reboard_wait;
}

bool BotDriver::wants_out(DmServer& server, const BotSenses& senses) {
    const DmVehicle* vehicle = server.vehicle_of(self_.id);
    if (landing_ || vehicle == nullptr) {
        return false;
    }

    ramming_ = self_.dice.unit() <
               ram_chance[static_cast<std::size_t>(self_.skill)];
    const bool low =
        vehicle->hull < leave_hull * vehicles::Hull::points_for(vehicle->kind);
    // The target out of sight where the vehicle cannot go, for a few decisions
    // running.
    cut_off_t_ = senses.target().has_value() && !senses.target_visible() &&
                         !reaches(vehicle->kind, senses.last_seen())
                     ? cut_off_t_ + decide_every
                     : 0.0f;
    const bool cut_off = cut_off_t_ >= cut_off_for;
    if (!low && !ride_.stuck_long() && !cut_off) {
        return false;
    }

    if (vehicle->kind != missions::VehicleMode::Hk) {
        return true;
    }

    landing_ = true;
    land_t_ = land_for;
    return false;
}

bool BotDriver::reaches(missions::VehicleMode kind, const Vec3& at) const {
    if (self_.roofed(BotSelf::eye_of(at))) {
        return false;  // indoors
    }

    return kind != missions::VehicleMode::Jeep ||
           ride_.on_mesh(at, mesh_reach);
}

bool BotDriver::drive(float dt, DmServer& server, BotOutput& output,
                      BotSenses& senses, BotGoals& goals) {
    server_ = &server;
    output_ = &output;
    sync_ram_targets(server);
    rocket_t_ -= dt;
    if (landing_) {
        land_t_ -= dt;
        ride_.drive(dt, std::nullopt, std::nullopt, RideStyle::Land);
        return ride_.landed() || land_t_ <= 0.0f;
    }

    std::optional<Vec3> drive_to;
    std::optional<Vec3> aim_at;
    RideStyle style = RideStyle::Arrive;
    const Vec3 p = self_.body.position;
    const DmPlayer* seen = senses.in_sight(server);
    if (seen != nullptr) {
        // After the target in sight: round it, or rams it.
        const DmPlayer& tgt = *seen;
        aim_at = BotSelf::eye_of(tgt.position);
        const bool on_foot = server.vehicle_of(*senses.target()) == nullptr;
        if (ride_.mode() == missions::VehicleMode::Jeep && ramming_ &&
            on_foot && flat(tgt.position - p) < ram_range) {
            drive_to = tgt.position;
            style = RideStyle::Ram;
        } else {
            drive_to = orbit(tgt.position,
                             ride_.mode() == missions::VehicleMode::Jeep
                                 ? jeep_orbit
                                 : hk_orbit,
                             dt);
        }
    } else if (senses.target().has_value()) {
        // To where it was last seen; there, given up.
        drive_to = senses.last_seen();
        if (flat(senses.last_seen() - p) < BotGoals::goal_reached * 2.0f) {
            senses.drop_target();
        }
    } else {
        drive_to = roam(dt, server, goals);
    }

    obstacles(server, style == RideStyle::Ram ? senses.target() : std::nullopt);
    ride_.drive(dt, drive_to, aim_at, style);
    return false;
}

std::optional<Vec3> BotDriver::roam(float dt, DmServer& server,
                                    BotGoals& goals) {
    // A roam goal; as near as the vehicle goes: somewhere else next.
    const bool rethink = goals.rethink(dt);
    if (goals.goal().has_value() && ride_.at_goal()) {
        goals.reached(server.now());
        goals.end_camp();
    }

    if (!goals.goal().has_value() || rethink) {
        goals.pick(server, GoalUse::Roam, self_.body.position, pick_from());
    }

    return goals.goal();
}

void BotDriver::obstacles(DmServer& server, std::optional<int> rammed) {
    std::vector<BotRide::Obstacle>& list = ride_.obstacles;
    list.clear();
    if (ride_.mode() != missions::VehicleMode::Jeep) {
        return;
    }

    for (const auto& entry : server.vehicles()) {
        const DmVehicle& vehicle = entry.second;
        if (vehicle.driver == 0 && !vehicle.wrecked) {
            list.push_back(BotRide::Obstacle{
                vehicle.position,
                vehicle.kind == missions::VehicleMode::Hk ? parked_hk
                                                          : parked_jeep});
        }
    }

    for (const auto& entry : server.players()) {
        const DmPlayer& player = entry.second;
        if (entry.first == self_.id || !player.alive ||
            (rammed.has_value() && entry.first == *rammed)) {
            continue;
        }
        const DmVehicle* vehicle = server.vehicle_of(entry.first);
        list.push_back(BotRide::Obstacle{
            player.position,
            vehicle != nullptr ? DmAvatar::vehicle_radius(vehicle->kind)
                               : BodyBlock::radius});
    }
}

Vec3 BotDriver::orbit(const Vec3& centre, float radius, float dt) {
    orbit_t_ -= dt;
    if (orbit_t_ <= 0.0f) {
        orbit_t_ = self_.dice.range(3.0f, 6.0f);
        orbit_dir_ = self_.dice.unit() < 0.5 ? -1.0f : 1.0f;
    }

    const Vec3 from = self_.body.position - centre;
    const float a = std::atan2(from.z, from.x) + orbit_dir_ * orbit_step;
    return centre + Vec3{std::cos(a), 0.0f, std::sin(a)} * radius;
}

void BotDriver::sync_ram_targets(DmServer& server) {
    for (const auto& entry : server.players()) {
        const int id = entry.first;
        if (id == self_.id || ram_proxies_.count(id) != 0) {
            continue;
        }

        auto proxy = std::make_unique<RamProxy>(
            [this, id] {
                const auto found = server_->players().find(id);
                if (found == server_->players().end()) {
                    return Vec3{0.0f, 0.0f, 0.0f};
                }
                return BotShots::centre_of(*server_, found->second);
            },
            [this, id] { return proxy_radius(*server_, id); },
            [this, id] { return server_->is_alive(id); },
            [this, id](float points) {
                if (output_ != nullptr) {
                    output_->hit(
                        self_.id, id, points,
                        vehicles::VehicleGuns::gun_of(
                            missions::VehicleMode::Jeep));
                }
            });
        ram_targets_.add(proxy.get());
        ram_proxies_.emplace(id, std::move(proxy));
    }
}

int BotDriver::gun(float distance) {
    if (rocket_t_ <= 0.0f && distance < rocket_range) {
        rocket_t_ = self_.dice.range(3.0f, 6.0f);
        return vehicles::VehicleGuns::pod_of(ride_.mode());
    }

    return vehicles::VehicleGuns::gun_of(ride_.mode());
}

}  // namespace skynet::net
