#pragma once

// Port of SkyNet.Game/Net/DmItemLayout.cs: where a deathmatch's items lie, as
// SKYNET.EXE v1.01 lays them out at a level start (0x11c200 → 0x11c34d /
// 0x11c3b0 / 0x11c407). No random choice anywhere:
//  - the spots are the arena's marker 100 spots only, in marker order
//    (0x11c34d; the vehicles' markers 101 / 102 hold no item);
//  - 0x11c3b0 moves the spot at index 7 to index 1, then the one now at index
//    4 to index 1 (0x11c3c7, each only when the list is that long);
//  - 0x11c407 walks DmProtocol::dos_items() in its order. A category of n
//    items with k kinds first lays one of each of its first min(n, k) kinds,
//    then spreads the rest over the weights: step = 0x10000 / rest, the pick
//    starts at step / 2 and moves on by step, the kind cursor kept;
//  - each item takes the next free spot (0x11c484); when none is left the
//    layout stops, and the remaining items (the later categories) are not
//    placed.

#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace skynet::net {

class DmItemLayout {
public:
    /// The spots' order after 0x11c3b0: indices into the marker-order list.
    static std::vector<int> spot_order(int count);

    /// The items (spot index, sprite) for the arena's item spots and the
    /// per-category counts (NETLEVEL keys).
    static std::vector<std::pair<int, int>> lay(
        int spots, const std::function<int(const std::string&)>& count_of);
};

}  // namespace skynet::net
