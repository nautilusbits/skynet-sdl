#pragma once

// A bot in a jeep or an HK: where it drives, whom it rams, when it gets out.

#include <map>
#include <memory>
#include <optional>
#include <vector>

#include "gameplay/vehicles/ramming.h"
#include "gameplay/weapons/damage.h"
#include "gameplay/weapons/weapon_data.h"
#include "net/bot_goals.h"
#include "net/bot_output.h"
#include "net/bot_ride.h"
#include "net/bot_self.h"
#include "net/bot_senses.h"
#include "net/dm_server.h"
#include "retroeng/core/math.h"
#include "world/missions/vehicle_mode.h"

namespace skynet::net {

class BotDriver {
public:
    /// How often the ride is weighed (s).
    static constexpr float decide_every = 1.0f;

    /// `rides`: what it drives with (the jeep's mesh and the HK's ceiling);
    /// none: no mesh, no ceiling. `self` must outlive it.
    BotDriver(BotSelf& self, const BotRides& rides);

    BotDriver(const BotDriver&) = delete;
    BotDriver& operator=(const BotDriver&) = delete;

    /// What it drives (Foot on foot).
    missions::VehicleMode vehicle() const { return ride_.mode(); }
    bool riding() const { return ride_.riding(); }
    /// The vehicle's heading on the wire: the jeep's car, the HK's view; on
    /// foot the view.
    float heading() const;
    /// The jeep's path corners still ahead (none in the HK).
    std::vector<retroeng::Vec3> path() const { return ride_.path(); }
    /// Times it boarded a vehicle; seconds driven; stuck spells, jeep bounces
    /// and HK crashes.
    int boarded() const { return boarded_; }
    float seconds() const { return ride_.seconds(); }
    int stuck() const { return ride_.stuck(); }
    int bounces() const { return ride_.bounces(); }
    int crashes() const { return ride_.crashes(); }

    /// Where a goal pick is made from.
    PickFrom pick_from() const;

    /// A new life: on foot.
    void spawn();
    /// Into the seat where the vehicle stands.
    void get_in(const DmVehicle& vehicle);
    /// Out of the seat beside the hull. The vehicle left, when it kept
    /// sticking, is not sought for a while.
    void get_out(BotAvoids& avoids, double now);

    /// The wait after a seat runs down.
    void tick(float dt) { reboard_t_ -= dt; }
    /// The ride is weighed (hull low, stuck for long, the target where the
    /// vehicle cannot go); true: out of the seat now (an HK lands first).
    bool wants_out(DmServer& server, const BotSenses& senses);

    /// A tick of the ride: lands, or after the target in sight, to where it was
    /// last seen, to a roam goal. True: landed, out of the seat.
    bool drive(float dt, DmServer& server, BotOutput& output,
               BotSenses& senses, BotGoals& goals);

    /// The vehicle's gun, now and then (near enough) its rockets.
    int gun(float distance);
    /// Takes the gun's shot from the energy; false: short of it.
    bool spend(const weapons::WeaponRecord& record) {
        return ride_.spend(record);
    }

private:
    bool reaches(missions::VehicleMode kind, const retroeng::Vec3& at) const;
    std::optional<retroeng::Vec3> roam(float dt, DmServer& server,
                                       BotGoals& goals);
    void obstacles(DmServer& server, std::optional<int> rammed);
    retroeng::Vec3 orbit(const retroeng::Vec3& centre, float radius, float dt);
    void sync_ram_targets(DmServer& server);

    BotSelf& self_;
    BotRide ride_;
    /// The ram's targets, one per player id (the ram holds raw pointers).
    DamageTargets ram_targets_;
    vehicles::Ramming ram_;
    std::map<int, std::unique_ptr<Damageable>> ram_proxies_;
    int seat_key_ = 0;
    int boarded_ = 0;
    float reboard_t_ = 0.0f;
    float land_t_ = 0.0f;
    bool landing_ = false;
    bool ramming_ = false;
    float rocket_t_ = 0.0f;
    float orbit_t_ = 0.0f;
    float orbit_dir_ = 1.0f;
    float cut_off_t_ = 0.0f;
    /// The ram's way to the game while it drives.
    DmServer* server_ = nullptr;
    BotOutput* output_ = nullptr;
};

}  // namespace skynet::net
