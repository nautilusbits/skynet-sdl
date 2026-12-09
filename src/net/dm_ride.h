#pragma once

// This machine's player in the arena's vehicles (step 9): the campaign's ride
// in a seat the server gives and takes, its hull the server's.

#include "gameplay/vehicles/vehicle_rig.h"
#include "net/dm_link.h"
#include "net/dm_state.h"

namespace skynet::campaign {
class GameSession;
}

namespace skynet::net {

class DmRide {
public:
    /// Both must outlive it.
    DmRide(campaign::GameSession& session, DmLink& link);

    DmRide(const DmRide&) = delete;
    DmRide& operator=(const DmRide&) = delete;

    /// The campaign's ride (the session's), a vehicle the server places here;
    /// null: none.
    vehicles::VehicleRig* rig() const { return rig_; }
    /// The vehicle driven (its key), 0 on foot.
    int driving() const { return driving_; }
    /// The heading on the wire: in a vehicle its own (the jeep's view is its
    /// turret).
    float car_yaw() const;
    /// The record a hit is credited to: the vehicle's gun while riding, else
    /// the one in hand.
    int weapon_in_hand() const;

    /// The use key in a deathmatch, before the level's: in a vehicle it climbs
    /// out; on foot it asks for the first free whole vehicle within
    /// DmProtocol::vehicle_board_reach. True when it took the press.
    bool use();

    /// What the server's word on a vehicle did to its driver here.
    enum class Word { Nothing, Hurt };
    /// The server's word on a vehicle: this machine's player boards it or is
    /// put out of it, its hull is set.
    Word follow(const DmVehicle& vehicle);
    /// Out of the seat on foot: beside the vehicle, 40 up (then he falls), the
    /// campaign's clear-spawn nudge on top. DOS steps the player 20 across
    /// (0x130e36); here that lies inside the parked hull's collider, which
    /// the nudge cannot see from inside, so he steps out step_aside to the
    /// right of the hull's middle (past the jeep's 57, the HK's 50).
    void step_out(const DmVehicle* vehicle = nullptr);
    /// The session gets its ride back.
    void release();

private:
    /// Climbing out: this far right of the hull's middle, and up.
    static constexpr float step_aside = 90.0f;
    static constexpr float step_up = 40.0f;
    /// Into the seat: the campaign's ride (the controller, the guns, the hull
    /// as the target) where the vehicle stands, facing its heading, its hull
    /// as the server has it.
    void board(const DmVehicle& vehicle);

    campaign::GameSession& session_;
    DmLink& link_;
    vehicles::VehicleRig* rig_ = nullptr;
    int driving_ = 0;
};

}  // namespace skynet::net
