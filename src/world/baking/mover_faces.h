#pragma once

// Port of SkyNet.Game/Baking/MoverFaces.cs: lifts a dynamic mesh's faces off
// the world faces that lie on their plane and face the same way (#72). DOS
// sorts its polygons, so a door sliding flush along a wall never flickers; a
// depth buffer cannot order the two. Every face of the mesh on such a plane
// moves `gap` in front of the wall's, along its normal:
//
//   before: wall ====|==== door        after: wall ====|
//                    (one plane)                       |==== door, 1 unit nearer
//
// A slide is checked along its whole travel (the offsets it passes). Only the
// drawn mesh moves; collision is built from the MAP records.

#include <vector>

#include "retroeng/core/math.h"
#include "world/baking/map_block.h"

namespace skynet::baking {

/// A dynamic mesh and the offsets its travel passes.
struct MoverPath {
    BlockDynamic mesh;
    std::vector<Vec3> path;
};

class MoverFaces {
public:
    /// How far in front of the wall's face a lifted face ends (world units):
    /// over ORIGINAL's depth step at the high detail's far distance (about 1
    /// unit at 3992, near plane 1, 32-bit depth).
    static constexpr float gap = 1.0f;

    /// The dynamic meshes, in the order given, with their faces that fight the
    /// world's lifted.
    static std::vector<BlockDynamic> separate(
        const std::vector<BlockBucket>& world,
        const std::vector<MoverPath>& dynamic);
};

}  // namespace skynet::baking
