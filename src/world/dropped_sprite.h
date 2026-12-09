#pragma once

// Port of SkyNet.Game/Campaign/GameSession.cs's `DroppedSprite`: something a
// destroyed record dropped on a map (the destruction table's sprite at the
// record's place), held under a negative id so a save can restore it and the
// next drop can count down. The id is a record's file offset when the drop is
// a weapon a dead enemy left (DmGame), so a drop's own id is always < 0.

#include "retroeng/core/math.h"

namespace skynet {

struct DroppedSprite {
    int id = 0;
    int sprite = 0;
    retroeng::Vec3 at{};

    bool operator==(const DroppedSprite& other) const {
        return id == other.id && sprite == other.sprite && at == other.at;
    }
    bool operator!=(const DroppedSprite& other) const {
        return !(*this == other);
    }
};

}  // namespace skynet
