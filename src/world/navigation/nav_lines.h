#pragma once

// A nav mesh and paths on it as line pairs, for the console's `navmesh on`.

#include <vector>

#include "retroeng/core/math.h"
#include "retroeng/render/vertex.h"
#include "world/navigation/nav_mesh.h"

namespace skynet::navigation {

struct NavLines {
    /// Lines float this far above the mesh, clear of the ground they lie on.
    static constexpr float lift = 6.0f;
    /// The jeep's mesh floats higher, apart from the soldier's it overlaps.
    static constexpr float jeep_lift = 24.0f;

    /// Every polygon edge of `nav` as line pairs.
    static std::vector<retroeng::render::Vertex> outline(
        const NavMesh& nav);

    /// As outline(), `lift` over the mesh.
    static std::vector<retroeng::render::Vertex> lifted(
        const NavMesh& nav, float lift);

    /// One path from `from` through `corners` as line pairs, appended.
    static void path(const retroeng::Vec3& from,
                     const std::vector<retroeng::Vec3>& corners,
                     std::vector<retroeng::render::Vertex>& into);
};

}  // namespace skynet::navigation
