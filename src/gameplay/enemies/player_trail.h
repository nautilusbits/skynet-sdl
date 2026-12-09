#pragma once

// Port of SkyNet.Game/Enemies/PlayerTrail.cs: where the soldier went, as
// SKYNET.EXE v1.01 keeps it for its hovers: a ring of 150 points {stamp, feet}
// at [0x90d3], filled with his place when he arrives (0x1229e4) and written a
// point further each time he is more than 5 units from the newest (0x122a32).
// A hover holds one point (its index, 0 none: the first slot can never be
// held) and the stamp it read there.
//
//   [0][1][2]...[head]...[149]   ahead: toward head, stamps not older;
//                                back: away from it

#include <array>
#include <vector>

#include "retroeng/core/math.h"

namespace skynet::enemies {

/// A save's PlayerTrail and the robots' clock that stamps it.
struct SavedTrail {
    double clock = 0.0;
    int head = 0;
    std::vector<int> stamps;
    std::vector<retroeng::Vec3> points;

    bool operator==(const SavedTrail& other) const {
        return clock == other.clock && head == other.head &&
               stamps == other.stamps && points == other.points;
    }
};

class PlayerTrail {
public:
    static constexpr int length = 150;
    /// The stamps' rate: DOS's frame counter [0x8c00] counts 70 a second
    /// (0x124c94).
    static constexpr double stamp_rate = 70.0;

    /// The newest point's index.
    int head() const { return head_; }
    /// Filled since the map was entered.
    bool ready() const { return ready_; }
    int stamp(int index) const {
        return stamps_[static_cast<std::size_t>(index)];
    }
    const retroeng::Vec3& at(int index) const {
        return points_[static_cast<std::size_t>(index)];
    }

    /// A new map: filled again with the soldier's place on his next tick.
    void clear() { ready_ = false; }

    /// The soldier's feet this tick: every slot his place at first (stamp
    /// 0), then a new point once he is more than 5 units from the newest.
    void record(const retroeng::Vec3& feet, int stamp);

    /// The point `n` newer than `node` while it still holds `stamp`
    /// (0x13b817); -1 when none.
    int ahead(int node, int stamp, int n) const;
    /// The point `n` older (0x13b7d8); -1 when none.
    int back(int node, int stamp, int n) const;

    SavedTrail save(double clock) const;
    /// A saved ring put back; one of the wrong length is ignored.
    void restore(const SavedTrail& saved);

private:
    enum class Later { Ahead, Back };

    bool holds(int node, int stamp) const;
    bool usable(int j, int stamp, Later way) const;

    std::array<int, length> stamps_{};
    std::array<retroeng::Vec3, length> points_{};
    int head_ = 0;
    bool ready_ = false;
};

}  // namespace skynet::enemies
