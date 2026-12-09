#pragma once

// Port of SkyNet.Game/Navigation/NavRecast.cs and RecastOutput.cs: the Recast
// driver (triangle soup in, tiled Detour mesh out) and its diagnostics in the
// engine's log. Nothing above NavMesh sees a Recast or Detour type: this header
// is the only place they are named.
//
//   triangles -> voxels per tile (Recast) -> polygons + detail -> Detour tiles
//                -> dtNavMesh
//                cell = NavBuild::cell_size x cell_height, agent = NavAgent
//
// Tiles bake in parallel but join the mesh in (x, z) order, so a bake is the
// same on every run.
//
// One difference from the C# port: DotRecast writes its diagnostics straight to
// the console, so the C# wraps the console's writers for the length of a bake
// (RecastOutput). Recast's C++ context has a virtual log, so the port simply
// hands it one that writes to the engine's log; nothing else goes through.

#include <cstdint>
#include <memory>
#include <vector>

#include "retroeng/core/math.h"
#include "retroeng/physics/collision_world.h"
#include "world/navigation/nav_agent.h"

class dtNavMesh;

namespace skynet::navigation {

/// The Detour mesh an owner keeps alive.
struct NavDetourMesh {
    dtNavMesh* mesh = nullptr;

    NavDetourMesh() = default;
    ~NavDetourMesh();
    NavDetourMesh(const NavDetourMesh&) = delete;
    NavDetourMesh& operator=(const NavDetourMesh&) = delete;
};

namespace recast {

/// The polygons one tile holds (Detour's verts per polygon).
constexpr int verts_per_polygon = 6;

/// The polygons a tile of a mesh of `tiles` tiles may hold: Detour gives a
/// polygon reference 32 bits, of which the tile's index takes its share and the
/// rest must leave at least ten for the salt. A mesh of up to 256 tiles gets
/// 16 384, a bigger one fewer.
int max_polys_per_tile(int tiles);

/// Bakes `verts` (x, y, z per corner) and `faces` (three corners each) inside
/// `min`-`max`; null when no tile holds a walkable polygon. `world`: the
/// collision the drops are probed in (NavAgent::max_drop: a second pass adds
/// them as one-way links).
std::shared_ptr<NavDetourMesh> bake(const std::vector<float>& verts,
                                    const std::vector<int>& faces,
                                    const retroeng::Vec3& min,
                                    const retroeng::Vec3& max,
                                    const NavAgent& agent,
                                    const NavBuild& build,
                                    const retroeng::physics::CollisionWorld& world);

}  // namespace recast

}  // namespace skynet::navigation
