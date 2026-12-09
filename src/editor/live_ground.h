#pragma once

// Port of SkyNet.Edit/LiveGround.cs: the shown level's ground as one collision
// field that follows the terrain edits. A changed rect rewrites only its
// corners (HeightField::set_corners), so picks, floor snaps and drops stand on
// the ground a stroke is shaping, dab by dab, with no rebuild.
//
//   model.take_dirty (cells, grown by one) -> corners col..end_col,
//   row..end_row -> set_corners

#include <cstddef>
#include <utility>
#include <vector>

#include "retroeng/physics/height_field.h"
#include "editor/terrain_edit.h"

namespace skynet::formats {
class WldTerrain;
}

namespace skynet::editor {

class TerrainModel;

class LiveGround {
public:
    explicit LiveGround(const retroeng::physics::HeightField& ground)
        : ground_(ground) {}

    /// The field of `wld` as the game builds it (LevelCollision::ground).
    static LiveGround of(const formats::WldTerrain& wld);

    retroeng::physics::HeightField& field() { return ground_; }
    const retroeng::physics::HeightField& field() const { return ground_; }

    /// The corners of `cells` (a cell's four corners each) from the model.
    void apply(TerrainModel& model, const GridRect& cells);

private:
    retroeng::physics::HeightField ground_;
};

}  // namespace skynet::editor
