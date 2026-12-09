#include "editor/live_ground.h"

#include <algorithm>
#include <cstddef>

#include "editor/terrain_mode.h"
#include "formats/wld_terrain.h"
#include "world/collision/level_collision.h"

namespace skynet::editor {

LiveGround LiveGround::of(const formats::WldTerrain& wld) {
    return LiveGround(LevelCollision::ground(wld));
}

void LiveGround::apply(TerrainModel& model, const GridRect& cells) {
    const int col0 = std::max(0, cells.col);
    const int row0 = std::max(0, cells.row);
    const int col1 = std::min(ground_.corners_x(), cells.end_col() + 1);
    const int row1 = std::min(ground_.corners_z(), cells.end_row() + 1);
    if (col1 <= col0 || row1 <= row0) {
        return;
    }

    std::vector<float> heights(
        static_cast<std::size_t>(col1 - col0) *
        static_cast<std::size_t>(row1 - row0));
    std::size_t i = 0;
    for (int row = row0; row < row1; ++row) {
        for (int col = col0; col < col1; ++col) {
            heights[i++] = model.height(col, row);
        }
    }

    ground_.set_corners(
        retroeng::physics::CornerRect{col0, row0, col1 - col0, row1 - row0},
        heights.data(), heights.size());
}

}  // namespace skynet::editor
