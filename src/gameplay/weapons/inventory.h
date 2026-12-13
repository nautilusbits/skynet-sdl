#pragma once

// Port of SkyNet.Game/Weapons/Inventory.cs: the soldier's arsenal. Owned
// records (+0x5c bit 0), the 13 shared pools, the two selection registers (the
// gun on FIRE, the thrown item on THROW) and their separate cooldowns:
//  - each gun keeps its own cooldown, counted down only while it is in hand
//    (0x125b76); the vehicle guns share one;
//  - no switch within switch_lock of the last one (0x1259c6, 0x125a85);
//  - a shot arms the cooldown at DOS's whole frames at 35 fps
//    (WeaponRecord::cooldown), counted down by the tick's delta; an empty pool
//    plays the dry sound after the same wait (0x1261b1 arms it first);
//  - the throw arms its own cooldown (rate 1: 36 DOS frames) before it looks
//    at the pool, and an empty item fails silently (FUN_001263cc);
//  - number keys 1-7 pick a group of key_groups, again to cycle in it; ';'/'\'' cycle the
//    owned records 0-12 (and the motion detector, record 13, while it is
//    owned), F1-F5 pick the thrown records 15, 14, 16, 18, 19.

#include <array>
#include <vector>

#include "gameplay/weapons/weapon_data.h"

namespace skynet::weapons {

/// What a trigger pull did.
enum class FireResult { Fired, Cooling, Dry, Empty, NotOwned };

/// A saved kit (Inventory::save()).
struct InventoryState {
    std::vector<bool> owned;
    std::vector<int> pools;
    int primary = 0;
    int thrown = 0;

    bool operator==(const InventoryState& other) const {
        return owned == other.owned && pools == other.pools &&
               primary == other.primary && thrown == other.thrown;
    }
    bool operator!=(const InventoryState& other) const {
        return !(*this == other);
    }
};

class Inventory {
public:
    /// No switch within 0x13 ticks of the 70 Hz clock [0x38c00] after the
    /// last one (0x1259c6 primary, 0x125a85 thrown).
    static constexpr float switch_lock = 0x13 / 70.0f;
    /// F1-F5 -> thrown record (the key poller's chain at 0x11b0f5).
    static constexpr std::array<int, 5> throw_keys{15, 14, 16, 18, 19};
    /// The thrown item selected at the start (0x4449a, on foot).
    static constexpr int default_thrown = 15;
    /// The primary held at the start (the Godot port: the UZI).
    static constexpr int default_primary = 1;
    /// The records ';' and '\'' step through (v1.00 0x435e0: records 0..12).
    static constexpr int cycle_count = 13;
    /// Keys 1-7 -> their records, tried in this order (v1.01 lists at
    /// 0x43668..0x436c4, read by the key poller 0x11b032; 8-0 have none).
    static const std::array<std::vector<int>, 7> key_groups;

    /// The kit of `table`: every pool at its initial count and the start
    /// list owned (reset()).
    explicit Inventory(const WeaponTable& table);

    const WeaponTable& table() const { return table_; }

    int primary() const { return primary_; }
    int thrown() const { return thrown_; }
    /// Seconds until the gun in hand may fire again.
    float fire_cooldown() const;
    float throw_cooldown() const { return throw_cooldown_; }

    /// The campaign start: the start list owned, every pool at its initial
    /// count, the UZI in hand and the MOLOTOV selected.
    void reset();

    /// The kit as it stands (owned records, pools, both selections): the
    /// mission-start snapshot RESTART MISSION goes back to (DOS FUN_0011d346 /
    /// FUN_0011d3b0).
    InventoryState save() const;
    /// Puts a saved kit back; the cooldowns start ready.
    void restore(const InventoryState& state);

    bool owns(int record) const;
    void grant(int record);
    /// Takes a record away (dm_game.gd drop_weapon: a TERMINATOR's spawn takes
    /// the HUMAN's motion detector); held, the next owned record comes into
    /// the hand.
    void take(int record);

    int pool(int pool) const;
    /// Adds to a pool, capped at its max; returns what was taken.
    int add_ammo(int pool, int amount);
    /// True when `pool` takes no more (at its max, or no such pool).
    bool pool_full(int pool) const;
    /// Rounds left for a record: its pool's count; -1 when it has none (the
    /// pipe).
    int ammo_for(int record) const;

    /// Counts the cooldowns down by one tick.
    void tick(float seconds);

    /// Takes a gun in hand; false when not owned or already held (DOS ignores
    /// the key).
    bool select(int record);

    /// The next owned record among 0..12 in `direction` (+/-1), selected; the
    /// motion detector (13, while owned) joins the ring after the super UZI,
    /// as the Godot port's wheel reaches it.
    bool cycle(int direction);

    /// A number key (FUN_00125981): a new group starts at its head, the same
    /// one steps on; the first owned record not in hand is selected (2: MACHINE
    /// GUN, ASSAULT RIFLE, UZI, ...).
    bool select_group(int group);

    /// Picks the thrown item (owned bit only: an empty one is selectable).
    bool select_thrown(int record);

    /// The next thrown item in F1-F5 order that is owned and not empty,
    /// selected (wraps; the touch screen's one button for F1-F5). False when
    /// no other one is left.
    bool cycle_thrown();

    /// One trigger pull of the gun: on success the cost is paid and the
    /// cooldown armed.
    FireResult try_fire(int record);

    /// One press of THROW: the cooldown is armed first, then an empty pool
    /// throws nothing.
    FireResult try_throw();

private:
    static constexpr float epsilon = 1e-4f;

    /// A record's cooldown: its own, the vehicle guns' shared one.
    float& wait_of(int record);
    float wait_of(int record) const;
    /// Counts a cooldown down by one tick.
    static void count_down(float& wait, float seconds);

    WeaponTable table_;
    std::vector<bool> owned_;
    std::vector<int> pools_;
    int primary_ = 0;
    int thrown_ = default_thrown;
    std::vector<float> cooldowns_;
    float mounted_cooldown_ = 0.0f;
    float throw_cooldown_ = 0.0f;
    // Seconds since the last switch of each register.
    float since_select_ = switch_lock;
    float since_thrown_ = switch_lock;
    // The group a number key last selected from and the index it took (DOS
    // 0x44472 + list +0); -1: none.
    int group_ = -1;
    int group_at_ = 0;
};

}  // namespace skynet::weapons
