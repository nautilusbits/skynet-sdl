#pragma once

// Port of SkyNet.Game/Hud/HudState.cs: one frame's read-out for the DOS panel
// (FUN_00131fd4), the Godot port's slot-to-record tables and the panel's
// number and gauge arithmetic.

#include <optional>
#include <string>

#include "retroeng/core/math.h"
#include "core/hud_art_set.h"
#include "gameplay/hud/crosshair_style.h"

namespace skynet::hud {

/// What the player rides: the crosshair and the secondary rocket record follow
/// it.
enum class HudVehicle { None = 0, Jeep = 1, Hk = 2 };

/// One frame's read-out for the DOS panel (FUN_00131fd4), as plain values the
/// game fills in. Weapon slots are DOS weapon records (WEAPONnn.IMG): the
/// caller maps its own slots (HudRecords has the Godot port's tables).
struct HudState {
    /// Health points (DOS 1000 for the soldier, 150 in multiplayer) and the
    /// maximum.
    float health = 0.0f;
    float max_health = 0.0f;
    /// Armour 0..1; in a vehicle its hull fraction (the ARMOR bar shows the
    /// hull).
    float armour = 0.0f;
    /// Radiation dose this frame (DOS units): RADCOUNT SAFE < 1, CAUTION < 35,
    /// else DANGER.
    float radiation = 0.0f;
    /// The primary weapon's record (icon), -1 none; its pool, -1 for a weapon
    /// without one (pipe, detector).
    int primary_record = 0;
    int primary_ammo = 0;
    /// The thrown item's record (or the vehicle's rockets), -1 none; its
    /// count, -1 hidden.
    int secondary_record = 0;
    int secondary_ammo = 0;
    /// The compass bearing: clockwise 11-bit (0..2047) incl. the marker-7 north
    /// offset; -1 no compass.
    int bearing = 0;
    HudVehicle vehicle = HudVehicle::None;
    /// F6: the panel hidden (the crosshair and messages stay).
    bool panel_hidden = false;
    /// No crosshair (scripted views, the rocket's eye).
    bool crosshair_hidden = false;
    /// The on-foot crosshair's look (DISPLAY's CROSSHAIR).
    CrosshairStyle crosshair = CrosshairStyle::Current;
    /// The aim point in screen pixels; nullopt: the middle of the view above
    /// the panel (DOS (160,80)).
    std::optional<retroeng::Vec2> aim_point;
    /// Seconds a planted satchel has left (HudFormat::countdown); negative:
    /// none.
    float countdown = -1.0f;
    /// The rocket's lock text (STRINGS.PRS TargetLock) under the crosshair;
    /// nullopt: no lock.
    std::optional<std::string> lock;

    static HudState empty();
};

/// The Godot port's slot -> DOS record tables (hud_panel.gd).
struct HudRecords {
    static constexpr int soldier_health = 1000;

    /// A thrown item's ammo pool -> its record (weapon table +0x4c): 14 pipe
    /// bomb, 15 molotov, 16 grenade, 18 canister, 19 satchel (record 17 is
    /// never handed out). -1 for a pool with none.
    static int pool_record(int pool);

    /// The vehicle's secondary, its rockets (pool 11): jeep 25, HK 22; -1
    /// otherwise.
    static int vehicle_second_record(HudVehicle vehicle);

    static constexpr int vehicle_second_pool = 11;
};

/// The panel's numbers and gauges (FUN_00132154, FUN_00132348, FUN_0013249c,
/// FUN_001323a2).
struct HudFormat {
    static constexpr int bar_width = 41;
    static constexpr int compass_window = 37;
    static constexpr int compass_ribbon = 185;

    /// The primary count: 4 digits, clamped 0..9999; nullopt for no pool.
    static std::optional<std::string> primary_count(int ammo);

    /// The secondary count: 3 digits, clamped 0..999; nullopt when hidden.
    static std::optional<std::string> secondary_count(int count);

    /// The satchel's countdown (DOS v1.01 act 0x1A, 0x138102; drawn by
    /// 0x1381a2): "Detonation in:" + two digits + " secs.", the digits p4
    /// (15) less the seconds gone rounded, i.e. the seconds left rounded half
    /// down. Nullopt for a negative `left`.
    static std::optional<std::string> countdown(float left);

    /// RADCOUNT.CFA's frame: SAFE / CAUTION / DANGER (the fourth is never
    /// shown).
    static int rad_frame(float dose);

    /// PANELBAR pixels filled for `fraction`: round(41 x v), at least 1 while
    /// v > 0.
    static int bar_fill(float fraction);

    /// COMPASS.IMG's offset in the window, <= 0: (angle x -148 + 1024) >> 11.
    static int compass_scroll(int bearing);

    /// A clockwise bearing in radians (0 = north) plus the marker-7 offset in
    /// degrees, as 11-bit units.
    static int bearing(float clockwise_radians, int north_degrees = 0);
};

}  // namespace skynet::hud
