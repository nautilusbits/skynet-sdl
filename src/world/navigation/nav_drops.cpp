// Port of SkyNet.Game/Navigation/NavDrops.cs (see nav_drops.h).

#include "world/navigation/nav_drops.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <set>
#include <tuple>

#include "DetourNavMesh.h"
#include "DetourNavMeshQuery.h"
#include "retroeng/physics/primitives.h"
#include "world/navigation/nav_joins.h"

namespace skynet::navigation::nav_drops {

namespace {

using retroeng::Vec3;
using retroeng::physics::CollisionWorld;

/// One sample this often along an open edge, and no two links' starts nearer.
constexpr float spacing = 64.0f;
/// How far past the edge the landing is looked for (the walk off carries the
/// body: at run speed it falls 160 u in under a second's 400 u).
constexpr std::array<float, 4> outward{48.0f, 80.0f, 120.0f, 160.0f};
/// The landing is on the mesh within this height and the agent's width.
constexpr float land_slack = 24.0f;
/// The start sits this far inside the edge (on its polygon).
constexpr float inset = 4.0f;
/// The low ray over the edge (a railing a walk does not cross).
constexpr float knee = 30.0f;
/// A climb link: a rise over min_climb (less is walked), its foot within
/// climb_out of the edge. Its top is the soldier's step-up: measured on
/// PlayerController, a run and a jump onto a ledge reach 82 u, the step-up
/// alone too (the jump adds nothing: there is no step-up in the air).
constexpr float min_climb = 16.0f;
constexpr float climb_out = 96.0f;
/// The step-up's reach over its 80 (measured: 82 u climbed, 84 not).
constexpr float climb_spare = 2.0f;
/// Landings this far apart in height are other levels (a pad, the street).
constexpr float level_band = 32.0f;
/// The search nodes the landing's query may visit (it only snaps).
constexpr int query_nodes = 64;

using Cell = std::tuple<int, int, int>;

/// What every probe of one find shares.
struct Probe {
    const NavAgent& agent;
    CollisionWorld& world;
    CollisionWorld::QueryContext context;
    dtNavMeshQuery* query = nullptr;
    dtQueryFilter filter;
    std::vector<Link> links;
    std::set<Cell> taken;

    bool ray(const Vec3& from, const Vec3& dir, float reach,
             retroeng::physics::Hit& hit) {
        return world.raycast(context, from, dir, reach, hit);
    }
};

Vec3 vert(const dtMeshTile& tile, int v) {
    const float* p = &tile.verts[static_cast<std::size_t>(v) * 3];
    return Vec3{p[0], p[1], p[2]};
}

/// The first landing out from `at` along `n`, if any.
void edge(Probe& probe, const Vec3& at, const Vec3& n) {
    const NavAgent& agent = probe.agent;
    const Vec3 chest{0.0f, agent.height * 0.5f, 0.0f};
    retroeng::physics::Hit hit;
    for (const float d : outward) {
        const Vec3 q = at + n * d;

        // A wall or a railing at the edge (knee to head): no drop that way,
        // and none farther.
        if (probe.ray(at + chest, n, d, hit) ||
            probe.ray(at + Vec3{0.0f, knee, 0.0f}, n, d, hit) ||
            probe.ray(at + Vec3{0.0f, agent.height, 0.0f}, n, d, hit)) {
            return;
        }

        retroeng::physics::Hit floor;
        if (!probe.ray(Vec3{q.x, at.y + land_slack, q.z}, -Vec3::unit_y(),
                       agent.max_drop + land_slack, floor)) {
            continue;
        }

        // Down past a step: a drop. Up to a step from a floor right by the edge
        // (a dirt pile by stairs that start above the ground, a pad the voxels
        // split off): a climb up.
        const float drop = at.y - floor.point.y;
        const bool climb = drop > min_climb &&
                           drop <= agent.step_height + climb_spare &&
                           d <= climb_out;
        if (!climb && (drop <= agent.step_height || drop > agent.max_drop)) {
            continue;
        }

        // Room to land standing (no slab right over the landing).
        if (probe.ray(floor.point + Vec3{0.0f, 1.0f, 0.0f}, Vec3::unit_y(),
                      agent.height, hit)) {
            continue;
        }

        const float centre[3] = {floor.point.x, floor.point.y, floor.point.z};
        const float box[3] = {agent.radius * 2.0f, land_slack,
                              agent.radius * 2.0f};
        dtPolyRef poly = 0;
        float land[3] = {0.0f, 0.0f, 0.0f};
        const dtStatus status = probe.query->findNearestPoly(
            centre, box, &probe.filter, &poly, land);
        if (dtStatusFailed(status) || poly == 0 ||
            std::fabs(land[1] - floor.point.y) > land_slack) {
            continue;
        }

        // One link a cell of the ledge to each level below it (a drop to the
        // street and a climb from the pad beside it both stay).
        const Cell cell{static_cast<int>(std::floor(at.x / spacing)),
                        static_cast<int>(std::floor(at.z / spacing)),
                        static_cast<int>(std::floor(land[1] / level_band))};
        if (!probe.taken.insert(cell).second) {
            return;
        }

        const Vec3 landing{land[0], land[1], land[2]};
        probe.links.push_back(climb ? Link{landing, at} : Link{at, landing});
        return;
    }
}

/// The open edges (no link to a neighbour: none baked, or a false join cut)
/// of one polygon.
void poly_edges(Probe& probe, const dtMeshTile& tile, const dtPoly& poly) {
    Vec3 centre{0.0f, 0.0f, 0.0f};
    for (int k = 0; k < poly.vertCount; k++) {
        centre += vert(tile, poly.verts[k]);
    }
    centre = centre / static_cast<float>(std::max(1, static_cast<int>(poly.vertCount)));

    for (int k = 0; k < poly.vertCount; k++) {
        if (nav_joins::linked(tile, poly, k)) {
            continue;  // a neighbour, here or across a tile's border
        }

        const Vec3 a = vert(tile, poly.verts[k]);
        const Vec3 b = vert(tile, poly.verts[(k + 1) % poly.vertCount]);
        const float along_x = b.x - a.x;
        const float along_z = b.z - a.z;
        const float len = std::hypot(along_x, along_z);
        if (len < 1.0f) {
            continue;
        }

        // The edge's outward normal (away from the polygon's middle).
        Vec3 n = Vec3{along_z, 0.0f, -along_x} / len;
        if (retroeng::dot(n, (a + b) / 2.0f - centre) < 0.0f) {
            n = -n;
        }

        const int count = std::max(1, static_cast<int>(len / spacing));
        for (int s = 0; s < count; s++) {
            const float t = (static_cast<float>(s) + 0.5f) /
                            static_cast<float>(count);
            edge(probe, retroeng::lerp(a, b, t) - n * inset, n);
        }
    }
}

}  // namespace

std::vector<Link> find(const dtNavMesh& nav, const NavAgent& agent,
                       const CollisionWorld& world) {
    // The rays leave the world as it is (raycast is a query; it is not const
    // for its owner-thread guard, which a context of its own skips).
    Probe probe{agent, const_cast<CollisionWorld&>(world), {}, nullptr, {}, {},
                {}};
    probe.query = dtAllocNavMeshQuery();
    if (probe.query == nullptr ||
        dtStatusFailed(probe.query->init(&nav, query_nodes))) {
        dtFreeNavMeshQuery(probe.query);
        return {};
    }

    for (int i = 0; i < nav.getMaxTiles(); i++) {
        const dtMeshTile* tile = nav.getTile(i);
        if (tile == nullptr || tile->header == nullptr) {
            continue;
        }

        for (int p = 0; p < tile->header->polyCount; p++) {
            poly_edges(probe, *tile, tile->polys[p]);
        }
    }

    dtFreeNavMeshQuery(probe.query);
    return std::move(probe.links);
}

}  // namespace skynet::navigation::nav_drops
