#pragma once

// The sprites that burn: the ones DOS draws at full light whatever the room
// (SKYNET.EXE v1.01 FUN_00124716), and the ENHANCED look's fires with their
// kind and size.

#include <map>
#include <utility>

namespace skynet {

/// The kinds the ENHANCED look shapes a fire into, which set its light's height.
enum class FireKind { Flame, Camp, Barrel, Wreck };

struct FireSprites {
    /// The sprites FUN_00124716 (v1.01) lights at 0x3f whatever the room: the
    /// fires — 192/0, 192/2, 206/1, 208/2-3, 216/5, 216/11-12, 218/0-3.
    static bool full_bright(int sprite_index);

    /// The ENHANCED fires: sprite index -> its kind and height scale.
    static const std::map<int, std::pair<FireKind, float>>& kinds();

    /// Burns: in kinds() or full_bright().
    static bool is_fire(int sprite_index);
};

}  // namespace skynet
