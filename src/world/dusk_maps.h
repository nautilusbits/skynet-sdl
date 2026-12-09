#pragma once

#include <array>

namespace skynet {

struct DuskMaps {
    /// Maps that draw the dusk dome SKY_SKY.3D (list 0x52d51).
    static const std::array<int, 4>& all() {
        static const std::array<int, 4> maps{250, 260, 270, 280};
        return maps;
    }

    /// Whether a map draws the dusk dome: its decade is in the list (missions
    /// 5-8; the Godot port treats every map of those decades the same).
    static bool contains(int map) {
        for (int dusk : all()) {
            if (map / 10 * 10 == dusk) {
                return true;
            }
        }
        return false;
    }
};

}  // namespace skynet
