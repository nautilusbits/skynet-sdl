#include "world/navigation/nav_lines.h"

#include <cstddef>

namespace skynet::navigation {

using retroeng::Vec2;
using retroeng::Vec3;
using retroeng::render::Vertex;

namespace {

Vertex point(const Vec3& at, float lift) {
    return Vertex{Vec3{at.x, at.y + lift, at.z}, Vec2{0.0f, 0.0f},
                  Vertex::white};
}

}  // namespace

std::vector<Vertex> NavLines::outline(const NavMesh& nav) {
    return lifted(nav, lift);
}

std::vector<Vertex> NavLines::lifted(const NavMesh& nav,
                                       float lift_by) {
    std::vector<Vertex> lines;
    for (const std::vector<Vec3>& poly : nav.outlines()) {
        if (poly.empty()) {
            continue;
        }
        for (std::size_t i = 0; i < poly.size(); ++i) {
            lines.push_back(point(poly[i], lift_by));
            lines.push_back(point(poly[(i + 1) % poly.size()], lift_by));
        }
    }
    return lines;
}

void NavLines::path(const Vec3& from,
                      const std::vector<Vec3>& corners,
                      std::vector<Vertex>& into) {
    Vec3 at = from;
    for (const Vec3& corner : corners) {
        into.push_back(point(at, lift));
        into.push_back(point(corner, lift));
        at = corner;
    }
}

}  // namespace skynet::navigation
