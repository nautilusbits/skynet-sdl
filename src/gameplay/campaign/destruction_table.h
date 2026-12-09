#pragma once

// Port of SkyNet.Game/Campaign/DestructionTable.cs: what a destroyed record
// leaves (FUN_00124293 -> FUN_00124619). The destruction table (v1.01 0x424d6,
// v1.00 0x423d6; 140 rows of 14 bytes {u16 effect[4], i16 spread, i16 drop
// list, i16 sound}, indexed by the link record's byte 0) names a drop list
// (v1.01 0x42c7e, v1.00 0x42b7e: 10 pointers to {i32 count, u16 sprite[count]});
// one sprite of the list is chosen at random, 0 = nothing. The sprite is a
// pickup when the item table lists it (crates -> ammo, lockers -> medkits),
// else scenery (the burning wrecks of list 2).

#include <vector>

#include "retroeng/core/sim_random.h"

namespace skynet::campaign {

class DestructionTable {
public:
    static constexpr int row_size = 14;
    static constexpr int row_count = 140;
    static constexpr int drop_list_count = 10;

    /// Destruction type 0's effect sprite (0xB300: bank 358, record 0), also
    /// the one a TRANSFRM.PRS stage shows (handler 0x120833).
    static constexpr int type_zero_effect = 0xB300;

    /// What a destruction shows and sounds.
    struct Blast {
        /// Its effect sprites (up to 4, 0 = none; bank = sprite >> 7); empty
        /// when the table was built from drop lists alone.
        std::vector<int> effects;
        /// -1 none, -2 one of explosions 33..36.
        int sound = -1;

        bool operator==(const Blast& other) const {
            return effects == other.effects && sound == other.sound;
        }
        bool operator!=(const Blast& other) const { return !(*this == other); }
    };

    DestructionTable(std::vector<int> drop_list,
                     std::vector<std::vector<int>> drops,
                     std::vector<Blast> blasts = {},
                     std::vector<int> spreads = {})
        : drop_list_(std::move(drop_list)),
          drops_(std::move(drops)),
          blasts_(std::move(blasts)),
          spreads_(std::move(spreads)) {}

    /// Per destruction type: the drop list (-1 none).
    const std::vector<int>& drop_list() const noexcept { return drop_list_; }
    /// Per drop list: the sprite choices (0 = nothing).
    const std::vector<std::vector<int>>& drops() const noexcept {
        return drops_;
    }
    /// Per destruction type: its effects and sound.
    const std::vector<Blast>& blasts() const noexcept { return blasts_; }

    /// Per destruction type: its effects' size (row +8, in 1/256 of their
    /// sprite's texels: FUN_001244bd passes it as FUN_0012420f's size).
    const std::vector<int>& spreads() const noexcept { return spreads_; }

    /// Whether `destroy_type` has a row of its own (else type 0's blast).
    bool listed(int destroy_type) const;

    /// The effects' size of a listed `destroy_type` (0: unknown).
    int spread_of(int destroy_type) const;

    /// Nothing drops.
    static const DestructionTable& empty();

    /// What a destruction of `destroy_type` shows and sounds (FUN_00124793,
    /// v1.01): type 0 is one blast of bank 358 (0xB300) and one of explosions
    /// 33..36; a listed type its row's effects and sound (FUN_001244bd).
    Blast blast_of(int destroy_type) const;

    /// The drop list of destruction type `destroy_type` (-1 none).
    int drop_list_of(int destroy_type) const;

    /// The sprite a destruction of `destroy_type` leaves, picked with
    /// `random`; -1 nothing.
    int pick_drop(int destroy_type, retroeng::SimRandom& random) const;

    /// The shipped table (assets/tables destruction + drop_lists).
    static DestructionTable load();

private:
    std::vector<int> drop_list_;
    std::vector<std::vector<int>> drops_;
    std::vector<Blast> blasts_;
    std::vector<int> spreads_;
};

}  // namespace skynet::campaign
