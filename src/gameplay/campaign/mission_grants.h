#pragma once

// Port of SkyNet.Game/Campaign/MissionGrants.cs: the ammo a won mission brings
// into the next one (SKYNET.EXE v1.01 FUN_00126605, called by the campaign loop
// FUN_0011c900 with the next mission's row; never on a new game, a jump or a
// restart). Per mission row a list of {pool, amount}, each capped at the pool's
// max: SkyNET's at 0x443c4, Future Shock's at 0x4423c. Example: Future Shock's
// row 10 (MAP.130) brings the two satchel charges its briefing asks for (issue
// #67).

#include <vector>

#include "formats/game_data.h"

namespace skynet::campaign {

/// One grant: an ammo pool and what it gains.
struct AmmoGrant {
    int pool = 0;
    int amount = 0;
};

class MissionGrants {
public:
    /// The grant on entering mission row `row`; none past the DOS table (a
    /// mod's missions).
    static const std::vector<AmmoGrant>& of(formats::GameKind game, int row);
};

}  // namespace skynet::campaign
