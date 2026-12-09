#pragma once

// How long a bot runs to a goal, and whether a path reaches it at all: a goal
// pick's path searches, on a budget.

#include <vector>

#include "net/bot_path.h"
#include "net/bot_self.h"
#include "retroeng/core/math.h"

namespace skynet::net {

class BotTravel {
public:
    /// Polygons a pick's path searches expand at most, all its goals
    /// together: a search for a cut-off goal expands every polygon it reaches
    /// (7 000 on MAP.601, 15-30 ms), and the budget keeps a pick's cost fixed,
    /// the same in every replay.
    static constexpr int pick_nodes = 6000;

    /// What a goal's path search says of it: reached, cut off, or nothing (the
    /// pick's search budget ran out first).
    enum class Reach {
        Yes,
        Cut,
        Unknown,
    };

    /// Both must outlive it.
    BotTravel(const BotSelf& self, BotPath& path) : self_(self), path_(path) {}

    BotTravel(const BotTravel&) = delete;
    BotTravel& operator=(const BotTravel&) = delete;

    /// A new pick: its search budget is whole.
    void start_pick() { pick_nodes_ = 0; }

    /// Seconds running straight to `to`.
    float straight(const retroeng::Vec3& to) const;
    /// Seconds running to `to` along the nav path (none: straight);
    /// unreachable when the path stops well short.
    float time(const retroeng::Vec3& to, Reach& reach);

    /// Path searches of the picks; those that found the goal cut off; the most
    /// polygons a pick's searches expanded.
    int searches() const { return searches_; }
    int cut() const { return cut_; }
    int most_nodes() const { return most_nodes_; }

private:
    /// The probe path's first leg it cannot climb (its end's index), -1 none.
    int bad_leg() const;
    bool climbable(const retroeng::Vec3& a, const retroeng::Vec3& b) const;
    /// The polygon leg `bad` of the probe crosses is blocked for good; false:
    /// none to block.
    bool block(int bad);

    const BotSelf& self_;
    BotPath& path_;
    std::vector<retroeng::Vec3> probe_;
    /// Polygons this pick's searches expanded so far.
    int pick_nodes_ = 0;
    int searches_ = 0;
    int cut_ = 0;
    int most_nodes_ = 0;
};

}  // namespace skynet::net
