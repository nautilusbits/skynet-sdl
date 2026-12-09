// Port of SkyNet.Game/Navigation/NavRecast.cs: the Recast driver (triangle soup
// in, tiled Detour mesh out) and its log through an rcContext.

#include "world/navigation/nav_recast.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "DetourNavMesh.h"
#include "DetourNavMeshBuilder.h"
#include "Recast.h"
#include "retroeng/core/job_system.h"
#include "retroeng/core/log.h"
#include "world/navigation/nav_agent.h"
#include "world/navigation/nav_drops.h"
#include "world/navigation/nav_joins.h"

namespace skynet::navigation {

namespace {

/// Cells per tile side: 64 x 8 u = a 512 u tile at the soldier's cell.
constexpr int tile_cells = 64;
constexpr int verts_per_poly = 6;
/// Recast's region sizes in cells (its demo's defaults): smaller islands drop,
/// smaller regions merge.
constexpr int min_region_cells = 8;
constexpr int merge_region_cells = 20;
constexpr float edge_max_cells = 12.0f;
constexpr float edge_max_error = 1.3f;
/// Detail mesh: height samples every 6 cells, within 1 cell height of the
/// ground.
constexpr float detail_sample = 6.0f;
constexpr float detail_error = 1.0f;
/// Recast's walkable area id, and the one flag every walkable polygon carries.
constexpr unsigned char walkable_area = 63;
constexpr unsigned short walk_flag = 1;
/// Detour's salt bits: a polygon reference's tile index and polygon index
/// leave at least this many.
constexpr int min_salt_bits = 10;
constexpr int reference_bits = 32;

/// Recast's diagnostics in the engine's log (RecastOutput.cs's job).
class LogContext : public rcContext {
public:
    explicit LogContext(bool state = true) : rcContext(state) {}

protected:
    void doLog(const rcLogCategory category, const char* msg,
               const int len) override {
        if (msg == nullptr || len <= 0) {
            return;
        }
        const std::string text(msg, static_cast<std::size_t>(len));
        if (category == RC_LOG_ERROR) {
            retroeng::Log::error("Nav", text);
        } else if (category == RC_LOG_WARNING) {
            retroeng::Log::warn("Nav", text);
        } else {
            retroeng::Log::debug("Nav", text);
        }
    }
};

/// How far inside its tile a link's start is kept (Detour takes a start on
/// the border for one outside the tile).
constexpr float border_gap = 2.0f;

/// One tile's build: its polygons and detail, and where it goes. The Detour
/// data is made from them per pass (the second with the drop links).
struct TileResult {
    int x = 0;
    int z = 0;
    rcPolyMesh* pmesh = nullptr;
    rcPolyMeshDetail* dmesh = nullptr;

    TileResult() = default;
    TileResult(const TileResult&) = delete;
    TileResult& operator=(const TileResult&) = delete;
    ~TileResult() {
        if (dmesh != nullptr) {
            rcFreePolyMeshDetail(dmesh);
        }
        if (pmesh != nullptr) {
            rcFreePolyMesh(pmesh);
        }
    }

    bool baked() const { return pmesh != nullptr && pmesh->npolys > 0; }
};

/// The links that start in each tile (x, z).
using TileLinks = std::map<std::pair<int, int>, std::vector<nav_drops::Link>>;

/// The triangles overlapping a box (each as nine floats, corner after corner).
struct Soup {
    std::vector<float> verts;
    std::vector<int> faces;
    /// The unindexed corners the rasteriser takes (x, y, z per corner).
    std::vector<float> unindexed;

    int count() const { return static_cast<int>(faces.size()) / 3; }
};

/// Tile (tx, tz) is within the build's reach of a spot (always, without
/// spots).
bool wanted(const NavBuild& build, const retroeng::Vec3& min, int tx, int tz) {
    if (!build.spots_set) {
        return true;
    }

    const float size = static_cast<float>(tile_cells) * build.cell_size;
    const Vec2 lo{min.x + static_cast<float>(tx) * size,
                  min.z + static_cast<float>(tz) * size};
    const Vec2 hi{lo.x + size, lo.y + size};
    const float reach_squared = build.reach * build.reach;
    for (const Vec2& spot : build.spots) {
        const float x = std::clamp(spot.x, lo.x, hi.x);
        const float y = std::clamp(spot.y, lo.y, hi.y);
        const float dx = spot.x - x;
        const float dy = spot.y - y;
        if (dx * dx + dy * dy <= reach_squared) {
            return true;
        }
    }

    return false;
}

/// The soup's triangles whose box overlaps `box`, as the rasteriser's own
/// layout.
Soup within(const Soup& soup, const retroeng::Vec3& box_min,
            const retroeng::Vec3& box_max) {
    Soup part;
    const int count = soup.count();
    for (int t = 0; t < count; ++t) {
        float low[3] = {soup.verts[static_cast<std::size_t>(t) * 9],
                        soup.verts[static_cast<std::size_t>(t) * 9 + 1],
                        soup.verts[static_cast<std::size_t>(t) * 9 + 2]};
        float high[3] = {low[0], low[1], low[2]};
        for (int c = 1; c < 3; ++c) {
            for (int axis = 0; axis < 3; ++axis) {
                const float value = soup.verts[static_cast<std::size_t>(t) * 9 +
                                               c * 3 + axis];
                low[axis] = std::min(low[axis], value);
                high[axis] = std::max(high[axis], value);
            }
        }
        if (high[0] < box_min.x || low[0] > box_max.x || high[1] < box_min.y ||
            low[1] > box_max.y || high[2] < box_min.z || low[2] > box_max.z) {
            continue;
        }

        for (int i = 0; i < 9; ++i) {
            part.unindexed.push_back(
                soup.verts[static_cast<std::size_t>(t) * 9 + i]);
        }
    }

    return part;
}

}  // namespace

NavDetourMesh::~NavDetourMesh() {
    if (mesh != nullptr) {
        dtFreeNavMesh(mesh);
        mesh = nullptr;
    }
}

namespace {

using retroeng::Vec3;

/// `p` moved border_gap inside tile `tile` on X and Z.
Vec3 inside(const Vec3& p, const Vec3& min, float size,
            const std::pair<int, int>& tile) {
    const float x0 = min.x + static_cast<float>(tile.first) * size;
    const float z0 = min.z + static_cast<float>(tile.second) * size;
    return Vec3{std::clamp(p.x, x0 + border_gap, x0 + size - border_gap), p.y,
                std::clamp(p.z, z0 + border_gap, z0 + size - border_gap)};
}

/// One baked tile as Detour data with its one-way links (`links`: dir 0, the
/// walk flag, as wide as the agent); empty when Detour makes none.
std::vector<unsigned char> tile_data(const TileResult& tile,
                                     const NavAgent& agent,
                                     const std::vector<nav_drops::Link>& links) {
    const rcPolyMesh& pmesh = *tile.pmesh;
    const rcPolyMeshDetail& dmesh = *tile.dmesh;
    std::vector<unsigned short> flags(static_cast<std::size_t>(pmesh.npolys),
                                      walk_flag);
    dtNavMeshCreateParams params{};
    params.verts = pmesh.verts;
    params.vertCount = pmesh.nverts;
    params.polys = pmesh.polys;
    params.polyAreas = pmesh.areas;
    params.polyFlags = flags.data();
    params.polyCount = pmesh.npolys;
    params.nvp = pmesh.nvp;
    params.detailMeshes = dmesh.meshes;
    params.detailVerts = dmesh.verts;
    params.detailVertsCount = dmesh.nverts;
    params.detailTris = dmesh.tris;
    params.detailTriCount = dmesh.ntris;
    params.walkableHeight = agent.height;
    params.walkableRadius = agent.radius;
    params.walkableClimb = agent.step_height;
    rcVcopy(params.bmin, pmesh.bmin);
    rcVcopy(params.bmax, pmesh.bmax);
    params.cs = pmesh.cs;
    params.ch = pmesh.ch;
    params.buildBvTree = true;
    params.tileX = tile.x;
    params.tileY = tile.z;
    params.tileLayer = 0;

    const std::size_t count = links.size();
    std::vector<float> con_verts(count * 6);
    std::vector<float> con_rad(count, agent.radius);
    std::vector<unsigned short> con_flags(count, walk_flag);
    std::vector<unsigned char> con_areas(count, walkable_area);
    std::vector<unsigned char> con_dir(count, 0);
    std::vector<unsigned int> con_ids(count);
    for (std::size_t i = 0; i < count; ++i) {
        const Vec3& a = links[i].first;
        const Vec3& b = links[i].second;
        float* v = con_verts.data() + i * 6;
        v[0] = a.x;
        v[1] = a.y;
        v[2] = a.z;
        v[3] = b.x;
        v[4] = b.y;
        v[5] = b.z;
        con_ids[i] = static_cast<unsigned int>(i);
    }
    if (count > 0) {
        params.offMeshConVerts = con_verts.data();
        params.offMeshConRad = con_rad.data();
        params.offMeshConFlags = con_flags.data();
        params.offMeshConAreas = con_areas.data();
        params.offMeshConDir = con_dir.data();
        params.offMeshConUserID = con_ids.data();
        params.offMeshConCount = static_cast<int>(count);
    }

    unsigned char* data = nullptr;
    int size = 0;
    std::vector<unsigned char> out;
    if (dtCreateNavMeshData(&params, &data, &size)) {
        out.assign(data, data + size);
        dtFree(data);
    }
    return out;
}

/// The tiles as one mesh, in (z, x) order (a bake is the same on every run);
/// each with the links that start in it (`links` null: none); false joins
/// cut.
std::shared_ptr<NavDetourMesh> assemble(const std::vector<TileResult>& results,
                                        const dtNavMeshParams& params,
                                        const NavAgent& agent,
                                        const TileLinks* links) {
    auto nav = std::make_shared<NavDetourMesh>();
    nav->mesh = dtAllocNavMesh();
    if (nav->mesh == nullptr) {
        return nullptr;
    }

    const dtStatus init = nav->mesh->init(&params);
    if (dtStatusFailed(init)) {
        retroeng::Log::warn("Nav", "bake: nav mesh init failed (" +
                                        std::to_string(init) + "), tiles " +
                                        std::to_string(params.maxTiles) +
                                        ", polys " +
                                        std::to_string(params.maxPolys));
        return nullptr;
    }

    std::vector<std::size_t> order;
    for (std::size_t i = 0; i < results.size(); ++i) {
        if (results[i].baked()) {
            order.push_back(i);
        }
    }
    std::sort(order.begin(), order.end(),
              [&results](std::size_t a, std::size_t b) {
                  if (results[a].z != results[b].z) {
                      return results[a].z < results[b].z;
                  }
                  return results[a].x < results[b].x;
              });

    const float size = params.tileWidth;
    for (const std::size_t i : order) {
        const TileResult& tile = results[i];
        std::vector<nav_drops::Link> mine;
        if (links != nullptr) {
            const auto found = links->find({tile.x, tile.z});
            if (found != links->end()) {
                mine = found->second;
            }
        }

        // A link landing in another tile takes a third link slot from this
        // tile's pool, which Detour sizes at two a link: a spare zero-length
        // link at its start buys the slots.
        const float x0 = params.orig[0] + static_cast<float>(tile.x) * size;
        const float z0 = params.orig[2] + static_cast<float>(tile.z) * size;
        const std::size_t own = mine.size();
        for (std::size_t k = 0; k < own; ++k) {
            const Vec3 to = mine[k].second;
            if (to.x < x0 || to.x >= x0 + size || to.z < z0 ||
                to.z >= z0 + size) {
                mine.push_back(nav_drops::Link{mine[k].first, mine[k].first});
            }
        }

        const std::vector<unsigned char> bytes = tile_data(tile, agent, mine);
        if (bytes.empty()) {
            continue;
        }

        // AddTile takes the data it is given (DT_TILE_FREE_DATA) and frees it
        // with dtFree, so it gets its own copy of the bytes.
        auto* data = static_cast<unsigned char*>(
            dtAlloc(bytes.size(), DT_ALLOC_PERM));
        if (data == nullptr) {
            continue;
        }
        std::memcpy(data, bytes.data(), bytes.size());
        const dtStatus status = nav->mesh->addTile(
            data, static_cast<int>(bytes.size()), DT_TILE_FREE_DATA, 0,
            nullptr);
        if (dtStatusFailed(status)) {
            dtFree(data);
        }
    }

    nav_joins::cut(*nav->mesh, agent.step_height);
    return nav;
}

}  // namespace

namespace recast {

int max_polys_per_tile(int tiles) {
    int tile_bits = 0;
    unsigned next = 1;
    while (next < static_cast<unsigned>(std::max(1, tiles))) {
        next <<= 1;
        ++tile_bits;
    }

    const int poly_bits =
        std::min(14, reference_bits - min_salt_bits - tile_bits);
    return 1 << std::max(1, poly_bits);
}

std::shared_ptr<NavDetourMesh> bake(const std::vector<float>& verts,
                                    const std::vector<int>& faces,
                                    const retroeng::Vec3& min,
                                    const retroeng::Vec3& max,
                                    const NavAgent& agent,
                                    const NavBuild& build,
                                    const retroeng::physics::CollisionWorld& world) {
    Soup soup;
    soup.verts = verts;
    soup.faces = faces;

    const float cs = build.cell_size;
    const float ch = build.cell_height;

    int tw = 0;
    int th = 0;
    {
        // The world's box, not the soup's: a bake covers the same tiles whatever
        // lies in it.
        const float bmin[3] = {min.x, min.y, min.z};
        const float bmax[3] = {max.x, max.y, max.z};
        rcCalcGridSize(bmin, bmax, cs, &tw, &th);
        tw = (tw + tile_cells - 1) / tile_cells;
        th = (th + tile_cells - 1) / tile_cells;
    }
    if (tw <= 0 || th <= 0) {
        return nullptr;
    }

    const int tiles = tw * th;
    std::vector<TileResult> results(static_cast<std::size_t>(tiles));

    // Every tile of the box (near a spot, when the build has spots), baked on
    // the job system.
    retroeng::JobSystem::shared().parallel_for(tiles, 1, [&](int index) {

        const int tx = index % tw;
        const int tz = index / tw;
        if (!wanted(build, min, tx, tz)) {
            return;
        }

        TileResult& out = results[static_cast<std::size_t>(index)];
        out.x = tx;
        out.z = tz;

        LogContext context(true);
        rcConfig cfg{};
        cfg.cs = cs;
        cfg.ch = ch;
        cfg.walkableSlopeAngle = agent.max_slope_degrees;
        cfg.walkableHeight =
            static_cast<int>(std::ceil(agent.height / cfg.ch));
        cfg.walkableClimb =
            static_cast<int>(std::floor(agent.step_height / cfg.ch));
        cfg.walkableRadius =
            static_cast<int>(std::ceil(agent.radius / cfg.cs));
        cfg.maxEdgeLen = static_cast<int>(edge_max_cells);
        cfg.maxSimplificationError = edge_max_error;
        cfg.minRegionArea =
            static_cast<int>(min_region_cells * min_region_cells);
        cfg.mergeRegionArea =
            static_cast<int>(merge_region_cells * merge_region_cells);
        cfg.maxVertsPerPoly = verts_per_poly;
        cfg.detailSampleDist = detail_sample * cs;
        cfg.detailSampleMaxError = detail_error * ch;
        cfg.tileSize = tile_cells;
        cfg.borderSize =
            static_cast<int>(std::ceil(agent.radius / cs)) + 3;

        // The tile's box: the world's, cut to this tile (the border grows it).
        const float tile_size = static_cast<float>(tile_cells) * cs;
        const float border = static_cast<float>(cfg.borderSize) * cs;
        cfg.bmin[0] = min.x + static_cast<float>(tx) * tile_size - border;
        cfg.bmin[1] = min.y;
        cfg.bmin[2] = min.z + static_cast<float>(tz) * tile_size - border;
        // Not cut at the world's edge (DotRecast RcBuilderConfig): Recast drops
        // the border cells of every side, so a cut edge lost real ground.
        cfg.bmax[0] = min.x + static_cast<float>(tx + 1) * tile_size + border;
        cfg.bmax[1] = max.y;
        cfg.bmax[2] = min.z + static_cast<float>(tz + 1) * tile_size + border;
        cfg.width = tile_cells + cfg.borderSize * 2;
        cfg.height = tile_cells + cfg.borderSize * 2;
        if (cfg.width <= 0 || cfg.height <= 0) {
            return;
        }

        const Soup part =
            within(soup, retroeng::Vec3{cfg.bmin[0], cfg.bmin[1], cfg.bmin[2]},
                   retroeng::Vec3{cfg.bmax[0], cfg.bmax[1], cfg.bmax[2]});
        if (part.unindexed.empty()) {
            return;
        }

        std::vector<unsigned char> areas(part.unindexed.size() / 9, 0);
        std::vector<int> corners(areas.size() * 3, 0);
        for (std::size_t i = 0; i < corners.size(); ++i) {
            corners[i] = static_cast<int>(i);
        }
        rcMarkWalkableTriangles(
            &context, cfg.walkableSlopeAngle, part.unindexed.data(),
            static_cast<int>(part.unindexed.size() / 3), corners.data(),
            static_cast<int>(areas.size()), areas.data());

        rcHeightfield* solid = rcAllocHeightfield();
        if (solid == nullptr ||
            !rcCreateHeightfield(&context, *solid, cfg.width, cfg.height,
                                 cfg.bmin, cfg.bmax, cfg.cs, cfg.ch)) {
            if (solid != nullptr) {
                rcFreeHeightField(solid);
            }
            return;
        }

        // Both sides collide: Recast walks only faces whose normal points up.
        // The soup's winding is fixed before this call (NavMesh::build).
        const bool rasterized = rcRasterizeTriangles(
            &context, part.unindexed.data(),
            static_cast<int>(part.unindexed.size() / 3), corners.data(),
            areas.data(), static_cast<int>(areas.size()), *solid,
            cfg.walkableClimb);
        if (!rasterized) {
            rcFreeHeightField(solid);
            return;
        }
        rcFilterLowHangingWalkableObstacles(&context, cfg.walkableClimb, *solid);
        rcFilterLedgeSpans(&context, cfg.walkableHeight, cfg.walkableClimb,
                           *solid);
        rcFilterWalkableLowHeightSpans(&context, cfg.walkableHeight, *solid);

        rcCompactHeightfield* chf = rcAllocCompactHeightfield();
        rcContourSet* cset = rcAllocContourSet();
        rcPolyMesh* pmesh = rcAllocPolyMesh();
        rcPolyMeshDetail* dmesh = rcAllocPolyMeshDetail();
        bool ok = chf != nullptr && cset != nullptr && pmesh != nullptr &&
                  dmesh != nullptr;
        ok = ok && rcBuildCompactHeightfield(&context, cfg.walkableHeight,
                                             cfg.walkableClimb, *solid, *chf);
        ok = ok && rcErodeWalkableArea(&context, cfg.walkableRadius, *chf);
        ok = ok && rcBuildDistanceField(&context, *chf);
        ok = ok && rcBuildRegions(&context, *chf, cfg.borderSize,
                                  cfg.minRegionArea, cfg.mergeRegionArea);
        ok = ok && rcBuildContours(&context, *chf, cfg.maxSimplificationError,
                                   cfg.maxEdgeLen, *cset);
        ok = ok && rcBuildPolyMesh(&context, *cset, cfg.maxVertsPerPoly, *pmesh);
        ok = ok && rcBuildPolyMeshDetail(&context, *pmesh, *chf,
                                         cfg.detailSampleDist,
                                         cfg.detailSampleMaxError, *dmesh);

        // The baked tile's polygons, kept for its Detour data; none when it
        // holds no walkable polygon.
        if (ok && pmesh->npolys > 0) {
            out.pmesh = pmesh;
            out.dmesh = dmesh;
        } else {
            if (dmesh != nullptr) {
                rcFreePolyMeshDetail(dmesh);
            }
            if (pmesh != nullptr) {
                rcFreePolyMesh(pmesh);
            }
        }

        if (cset != nullptr) {
            rcFreeContourSet(cset);
        }
        if (chf != nullptr) {
            rcFreeCompactHeightfield(chf);
        }
        rcFreeHeightField(solid);
    });

    dtNavMeshParams params{};
    rcVcopy(params.orig, &min.x);
    params.tileWidth = static_cast<float>(tile_cells) * cs;
    params.tileHeight = static_cast<float>(tile_cells) * cs;
    params.maxTiles = std::max(1, tiles);
    params.maxPolys = max_polys_per_tile(tiles);
    std::shared_ptr<NavDetourMesh> nav =
        assemble(results, params, agent, nullptr);
    if (nav == nullptr || agent.max_drop <= agent.step_height) {
        return nav;
    }

    // A second pass with the drop links found on the first mesh, each in the
    // tile its start lies in, the start kept off the tile's border, the end at
    // most a tile over.
    const std::vector<nav_drops::Link> drops =
        nav_drops::find(*nav->mesh, agent, world);
    const float size = params.tileWidth;
    TileLinks by_tile;
    for (const nav_drops::Link& link : drops) {
        const std::pair<int, int> tile{
            static_cast<int>(std::floor((link.first.x - min.x) / size)),
            static_cast<int>(std::floor((link.first.z - min.z) / size))};
        const retroeng::Vec3 from = inside(link.first, min, size, tile);
        if (std::fabs(link.second.x - from.x) < size &&
            std::fabs(link.second.z - from.z) < size) {
            by_tile[tile].push_back(nav_drops::Link{from, link.second});
        }
    }

    return assemble(results, params, agent, &by_tile);
}

}  // namespace recast

}  // namespace skynet::navigation
