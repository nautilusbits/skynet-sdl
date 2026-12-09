#pragma once

// What a network game takes over from the session it plays in; null hooks
// leave the campaign's own.

#include <functional>

#include "retroeng/core/math.h"

namespace skynet::campaign {

struct DeathmatchHooks {
    /// A deathmatch host's crate drops (an item sprite and where it lies),
    /// handed to the server's item list; null elsewhere (a client drops no item
    /// of its own).
    std::function<void(int sprite, const retroeng::Vec3& at)> drop;
    /// A destroyed record's radial blast (its source record, where, the
    /// strength) in a network game, which owns it; null: the weapons' blast over
    /// every target and the soldier, as in the campaign.
    std::function<void(int source, const retroeng::Vec3& at, float strength)>
        level_blast;
    /// A deathmatch's other bodies, after the soldier's move each tick: (where
    /// he stood, where the move put him) -> where he may stand (the net body
    /// block); null elsewhere.
    std::function<retroeng::Vec3(const retroeng::Vec3& before,
                                 const retroeng::Vec3& after)>
        block;
    /// A deathmatch's use key before the level's (boarding or leaving a
    /// vehicle): true when it took the press.
    std::function<bool()> use;
};

}  // namespace skynet::campaign
