#pragma once

// Port of SkyNet.Game/Weapons/WeaponData.cs: the weapon, ammo and pool records
// of SKYNET.EXE v1.01 and the table built from assets/tables (weapons,
// ammo_types, ammo_pools, start_weapons; see GameTables).

#include <array>
#include <string>
#include <vector>

#include "formats/game_data.h"

namespace skynet::weapons {

/// How an ammo type flies (ammo +0x00, the callback): an instant ray, a lobbed
/// body under gravity, or a straight bolt drawn with a .3D model.
enum class AmmoFamily { Hitscan, Gravity, Bolt };

/// One ammo-type record (SKYNET.EXE v1.01 0x40828, stride 0x32). `damage`
/// keeps the sign: negative is a blast of |damage| besides the direct hit.
/// `sprite` is the in-flight sprite index (bank << 7 | record) of a gravity
/// type, `model` the .3D of a bolt; `impact_bank` is the effect bank (-1
/// none). `reach` (+0x24) is set on the pipe's type only: the melee reach.
struct AmmoRecord {
    static constexpr int flag_bounce = 0x01;
    static constexpr int flag_follow_camera = 0x08;
    static constexpr int flag_homing = 0x10;
    /// +0x28 bit 2: the shot takes the lock and steers to it (0x126656,
    /// 0x12311f -> 0x123fdc).
    static constexpr int flag_steered = 0x04;
    /// The ammo lifetimes count about 35 ticks a second. No shot uses one as
    /// a fuse: DOS reads +0x18 only as the explosion's light (0x1234b1), and
    /// every shot ends by Projectile::flight_range.
    static constexpr float ticks_per_second = 35.0f;

    AmmoRecord() = default;
    AmmoRecord(int index_, AmmoFamily family_, std::string model_, int sprite_,
               int impact_bank_, int damage_, int effect_size_,
               int life_ticks_, int fire_sound_, int impact_sound_, int reach_,
               int flags_, int pieces_, int piece_type_);

    int index = 0;
    AmmoFamily family = AmmoFamily::Hitscan;
    std::string model;
    int sprite = 0;
    int impact_bank = -1;
    int damage = 0;
    int effect_size = 0;
    int life_ticks = 0;
    int fire_sound = -1;
    int impact_sound = -1;
    int reach = 0;
    int flags = 0;
    int pieces = 0;
    int piece_type = 0;

    bool bounces() const { return (flags & flag_bounce) != 0; }
    bool follow_camera() const { return (flags & flag_follow_camera) != 0; }
    bool steered() const { return (flags & flag_steered) != 0; }
    bool is_melee() const { return reach > 0; }
    float life() const {
        return static_cast<float>(life_ticks) / ticks_per_second;
    }
    /// |damage|: the direct hit and, when blasts(), the blast strength.
    float strength() const {
        return damage < 0 ? -static_cast<float>(damage)
                          : static_cast<float>(damage);
    }
    bool blasts() const { return damage < 0; }
};

/// One weapon record (SKYNET.EXE v1.01 0x43714, stride 0x60). `speed` (+0x18)
/// is the launch speed along the shot (bullets 4500, lasers 1800, rockets 1200,
/// launcher 2200, thrown 500, satchel 50) and `lift` (+0x1c) the shot's fall
/// (392 for the launcher and the thrown items, 0x1261b1/0x1263cc). The muzzle is from
/// the eye in the view's frame: x right, y down, z ahead (DOS adds 20 to z).
struct WeaponRecord {
    /// +0x5c bit 1: the shot flies at the point under the crosshair (else
    /// along the view).
    static constexpr int flag_aimed = 0x02;
    /// The port's DOS frame rate (owner, 2026-11-09, as the robots' fire) and
    /// its frame time [0x43200] in 16.16 s: 0x1000000 / (35 << 8).
    static constexpr int dos_fps = 35;
    static constexpr int dos_frame_time = 0x1000000 / (dos_fps << 8);

    WeaponRecord() = default;
    WeaponRecord(int index_, std::string name_, int ammo_type_, int speed_,
                 int lift_, int rate_, int muzzle_x_, int muzzle_y_,
                 int muzzle_z_, int fire_sound_, int pool_, int cost_,
                 int select_sound_, int dry_sound_, int flags_, int view_x_);

    int index = 0;
    std::string name;
    int ammo_type = -1;
    int speed = 0;
    int lift = 0;
    int rate = 0;
    int muzzle_x = 0;
    int muzzle_y = 0;
    int muzzle_z = 0;
    int fire_sound = -1;
    int pool = -1;
    int cost = 1;
    int select_sound = -1;
    int dry_sound = -1;
    int flags = 0;
    int view_x = 0;
    /// +0x20: the view's kick along the shot on firing (negative: back;
    /// rocket -30), 0x12621e.
    int recoil = 0;

    bool aimed() const { return (flags & flag_aimed) != 0; }
    /// Seconds between shots: DOS arms 0x10000 / rate (16.16 s, 0x1261b1),
    /// takes each frame's time off (0x125b76) and fires on the first frame
    /// below 1: whole frames at 35 fps (UZI 5 -> 8 frames, 4.4/s; laser 6 ->
    /// 6, 5.8/s).
    float cooldown() const {
        if (rate <= 0) {
            return 1.0f;
        }
        const int frames = (0x10000 / rate + dos_frame_time - 1) / dos_frame_time;
        return static_cast<float>(frames) / static_cast<float>(dos_fps);
    }
};

/// An ammo pool {initial, max} (0x440ec, 13 x 12 bytes).
struct PoolRecord {
    int initial = 0;
    int max = 0;
};

/// The weapon, ammo and pool tables and the campaign start list: SKYNET.EXE
/// v1.01's, as shipped in assets/tables.
class WeaponTable {
public:
    static constexpr int weapon_stride = 0x60;
    static constexpr int weapon_count = 26;
    static constexpr int ammo_stride = 0x32;
    static constexpr int ammo_count = 25;
    static constexpr int pool_count = 13;
    /// The thrown items (second register, F1-F5): records 14-19, 17 never
    /// owned.
    static constexpr int first_thrown = 14;
    static constexpr int last_thrown = 19;
    /// Records 20-25 are the vehicle guns; 13 the motion detector.
    static constexpr int first_vehicle = 20;
    static constexpr int motion_detector = 13;
    static constexpr int super_uzi = 12;
    static constexpr int pipe = 0;

    /// The on-foot names (STRINGS.PRS + the CFA art, as the Godot port keys its
    /// slots).
    static const std::array<const char*, weapon_count>& names();

    WeaponTable() = default;
    WeaponTable(std::vector<WeaponRecord> weapons_,
                std::vector<AmmoRecord> ammo_,
                std::vector<PoolRecord> pools_, std::vector<int> start,
                std::string source_);

    std::vector<WeaponRecord> weapons;
    std::vector<AmmoRecord> ammo;
    std::vector<PoolRecord> pools;
    std::vector<int> start_list;
    /// Where the weapon table came from: "embedded", or a mod's file.
    std::string source;

    /// The ammo type of `weapon`, or null when its type is out of range.
    const AmmoRecord* ammo_of(const WeaponRecord& weapon) const;

    /// The fire sound: the record's +0x48, or its ammo type's +0x1c when that
    /// is -1.
    int fire_sound_of(const WeaponRecord& weapon) const;

    /// The same tables with another campaign start list (Future Shock's).
    WeaponTable with_start_list(std::vector<int> start) const;

    /// The shipped tables with `game`'s start list (Future Shock: the pipe
    /// alone on foot, then the thrown items and vehicle guns). SkyNET's also
    /// owns the motion detector: v1.00's list (0x43470) began 0, 13, 1, ...;
    /// v1.01's (0x4356c, one dword shorter) dropped it, the owner's DOS game
    /// has it on key 1 with the pipe.
    static WeaponTable for_game(formats::GameKind game);

    /// The shipped tables with SkyNET's start list.
    static WeaponTable shipped();

    /// The shipped tables with the data's game's start list.
    static WeaponTable load(const formats::GameData& data);
};

}  // namespace skynet::weapons
