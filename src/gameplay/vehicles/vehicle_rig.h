#pragma once

// Port of SkyNet.Game/Vehicles/VehicleRig.cs: the session's vehicles. The rig
// owns the controller, the hull, the ram test and (when riding) the guns, and
// wires them to the session:
//  - the controller's sounds go to the session's SoundBank (2D, -6 dB), the
//    hull's hurt to HIT2.RAW (-3 dB), and each ram to the log
//    ("[ram] points at speed u/s -> outcome");
//  - the session's Ride is this rig, so a save keeps the ride and a load
//    climbs back in, and its Moved hook is the map's fence (MAP.260's
//    invisible wall);
//  - a map is entered in the mission's vehicle (the mission table, or an
//    instance's own vehicle) with the map's HK ceiling and fence.
//
// Boarding mounts the guns on the WeaponSystem: the soldier is the target on
// foot, the hull in a vehicle; the vehicle records are granted afresh, and the
// jeep's engine starts. Needs no renderer; CockpitRenderer draws the cockpit.
// A ride changes three places: the body (PlayerController's mover is the
// VehicleController), the guns (WeaponSystem's mount is VehicleGuns: no weapon
// keys, FIRE the gun, THROW the rockets; the on-foot kit is untouched and back
// on foot) and the target (WeaponSystem's player is the Hull, so robots aim at
// it and their shots and blasts wear the hull, not the soldier; a wrecked hull
// kills him).

#include <optional>

#include "gameplay/campaign/save_game.h"
#include "gameplay/hud/hud_state.h"
#include "gameplay/vehicles/hull.h"
#include "gameplay/vehicles/map_border.h"
#include "gameplay/vehicles/ramming.h"
#include "gameplay/vehicles/vehicle_controller.h"
#include "gameplay/vehicles/vehicle_guns.h"
#include "world/missions/vehicle_mode.h"

namespace skynet::campaign {
class GameSession;
}

namespace skynet::vehicles {

class VehicleRig : public campaign::VehicleSaver {
public:
    /// The hurt sound (the Godot port's take_damage).
    static constexpr const char* hit_sound = "HIT2.RAW";

    explicit VehicleRig(campaign::GameSession& session);

    VehicleRig(const VehicleRig&) = delete;
    VehicleRig& operator=(const VehicleRig&) = delete;

    VehicleController& controller() noexcept { return controller_; }
    const VehicleController& controller() const noexcept { return controller_; }
    Hull& hull() noexcept { return hull_; }
    const Hull& hull() const noexcept { return hull_; }
    /// The guns while riding, null on foot.
    VehicleGuns* guns() noexcept { return guns_ ? &*guns_ : nullptr; }
    const VehicleGuns* guns() const noexcept { return guns_ ? &*guns_ : nullptr; }
    /// The jeep's ram test, on the session's targets.
    Ramming& ramming() noexcept { return ramming_; }
    /// The current map's fence (marker pairs 30-39); it holds on foot too.
    const MapBorder& border() const noexcept { return border_; }

    missions::VehicleMode mode() const noexcept { return controller_.mode(); }
    bool riding() const noexcept { return controller_.mode() != missions::VehicleMode::Foot; }

    /// The map was entered: the mission's vehicle (or the instance's), the
    /// map's ceiling and fence, a fresh ram wait list, and the seat taken (the
    /// HK rises 400 on a level start).
    void map_entered();

    /// Climbs into `mode` (or out, for VehicleMode::Foot) where the body
    /// stands. `entry_rise`: a level start raises the HK's eye.
    void board(missions::VehicleMode mode, bool entry_rise = false);

    /// The session's Moved hook: the map fence puts a move that left it back
    /// and says the edge hint once: the car is stopped, and the edge band
    /// prints hint slot 8 ([G9]).
    void fence(const retroeng::Vec3& before);

    // --- VehicleSaver ---
    /// The ride for a save: nullopt on foot.
    std::optional<campaign::SavedVehicle> save() override;
    /// A loaded ride: board() into its mode where the save put the body (no
    /// entry rise), then its hull, energy, motion and height (the view's pitch
    /// kept).
    void restore(const campaign::SavedVehicle& saved) override;

    /// The HUD's vehicle (the crosshair, the rocket record).
    static hud::HudVehicle hud_vehicle(missions::VehicleMode mode);
    /// The panel's read-out with the vehicle filled in: CROSHAIR.IMG, the
    /// gun's energy, the rockets as the secondary, the hull on the ARMOR bar
    /// (the same state on foot).
    hud::HudState hud(hud::HudState state);

private:
    campaign::GameSession& session_;
    VehicleController controller_;
    Hull hull_;
    Ramming ramming_;
    std::optional<VehicleGuns> guns_;
    MapBorder border_;
};

}  // namespace skynet::vehicles
