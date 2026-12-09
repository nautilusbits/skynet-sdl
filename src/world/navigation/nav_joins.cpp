// Port of SkyNet.Game/Navigation/NavJoins.cs (see nav_joins.h).

#include "world/navigation/nav_joins.h"

#include <array>
#include <cmath>
#include <cstdint>
#include <set>
#include <utility>

#include "DetourNavMesh.h"
#include "DetourNavMeshQuery.h"

namespace skynet::navigation::nav_joins {

namespace {

/// Points along a shared edge, ends kept inside: a slope crossing the edge
/// shows.
constexpr std::array<float, 5> samples{0.05f, 0.275f, 0.5f, 0.725f, 0.95f};
/// A link's portion of its edge is in 255ths (Detour's bmin/bmax); 0xff: not
/// on an edge.
constexpr float portion_scale = 255.0f;
constexpr unsigned char no_edge = 0xff;
/// The search nodes the cut's query may visit (it only finds closest points).
constexpr int query_nodes = 64;

using Pair = std::pair<dtPolyRef, dtPolyRef>;

/// The two sides of `link`'s edge lie more than `step` apart somewhere.
bool steep(const dtNavMesh& nav, const dtNavMeshQuery& query,
           const dtMeshTile& tile, const dtPoly& poly, dtPolyRef self,
           const dtLink& link, float step) {
    const dtMeshTile* other_tile = nullptr;
    const dtPoly* other = nullptr;
    nav.getTileAndPolyByRefUnsafe(link.ref, &other_tile, &other);
    if (other->getType() == DT_POLYTYPE_OFFMESH_CONNECTION) {
        return false;
    }

    // The edge's part this link covers: all of it inside a tile, a stretch
    // across a border.
    const float* a = &tile.verts[poly.verts[link.edge] * 3];
    const float* b = &tile.verts[poly.verts[(link.edge + 1) % poly.vertCount] * 3];
    const float lo = link.side == no_edge ? 0.0f : link.bmin / portion_scale;
    const float hi = link.side == no_edge ? 1.0f : link.bmax / portion_scale;
    for (const float s : samples) {
        const float t = lo + (hi - lo) * s;
        const float at[3] = {a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t,
                             a[2] + (b[2] - a[2]) * t};
        float mine[3] = {at[0], at[1], at[2]};
        float theirs[3] = {at[0], at[1], at[2]};
        query.closestPointOnPoly(self, at, mine, nullptr);
        query.closestPointOnPoly(link.ref, at, theirs, nullptr);
        if (std::fabs(mine[1] - theirs[1]) > step) {
            return true;
        }
    }

    return false;
}

/// Adds the false joins of `tile`'s polygons to `cut` (both ways).
void find(const dtNavMesh& nav, const dtNavMeshQuery& query,
          const dtMeshTile& tile, float step, std::set<Pair>& cut) {
    const dtPolyRef base = nav.getPolyRefBase(&tile);
    for (int p = 0; p < tile.header->polyCount; p++) {
        const dtPoly& poly = tile.polys[p];
        if (poly.getType() == DT_POLYTYPE_OFFMESH_CONNECTION) {
            continue;
        }

        const dtPolyRef self = base | static_cast<dtPolyRef>(p);
        for (unsigned int l = poly.firstLink; l != DT_NULL_LINK;
             l = tile.links[l].next) {
            const dtLink& link = tile.links[l];
            if (link.edge == no_edge || cut.count({self, link.ref}) != 0 ||
                !steep(nav, query, tile, poly, self, link, step)) {
                continue;
            }

            cut.insert({self, link.ref});
            cut.insert({link.ref, self});
        }
    }
}

/// Frees `tile`'s links listed in `cut`; how many.
int unlink(const dtNavMesh& nav, dtMeshTile& tile, const std::set<Pair>& cut) {
    const dtPolyRef base = nav.getPolyRefBase(&tile);
    int removed = 0;
    for (int p = 0; p < tile.header->polyCount; p++) {
        dtPoly& poly = tile.polys[p];
        const dtPolyRef self = base | static_cast<dtPolyRef>(p);
        unsigned int prev = DT_NULL_LINK;
        unsigned int l = poly.firstLink;
        while (l != DT_NULL_LINK) {
            dtLink& link = tile.links[l];
            const unsigned int next = link.next;
            if (link.edge == no_edge || cut.count({self, link.ref}) == 0) {
                prev = l;
                l = next;
                continue;
            }

            // Out of the polygon's chain, onto the tile's free list.
            if (prev == DT_NULL_LINK) {
                poly.firstLink = next;
            } else {
                tile.links[prev].next = next;
            }

            link.next = tile.linksFreeList;
            tile.linksFreeList = l;
            removed++;
            l = next;
        }
    }

    return removed;
}

}  // namespace

int cut(dtNavMesh& nav, float step) {
    dtNavMeshQuery* query = dtAllocNavMeshQuery();
    if (query == nullptr || dtStatusFailed(query->init(&nav, query_nodes))) {
        dtFreeNavMeshQuery(query);
        return 0;
    }

    // Tiles come out const only (the mesh's own non-const getTile is
    // private); the mesh is ours to change.
    const dtNavMesh& view = nav;
    std::set<Pair> pairs;
    for (int i = 0; i < nav.getMaxTiles(); i++) {
        const dtMeshTile* tile = view.getTile(i);
        if (tile != nullptr && tile->header != nullptr) {
            find(nav, *query, *tile, step, pairs);
        }
    }
    dtFreeNavMeshQuery(query);

    if (pairs.empty()) {
        return 0;
    }

    int removed = 0;
    for (int i = 0; i < nav.getMaxTiles(); i++) {
        const dtMeshTile* tile = view.getTile(i);
        if (tile != nullptr && tile->header != nullptr) {
            removed += unlink(nav, *const_cast<dtMeshTile*>(tile), pairs);
        }
    }

    return removed;
}

bool linked(const dtMeshTile& tile, const dtPoly& poly, int edge) {
    for (unsigned int l = poly.firstLink; l != DT_NULL_LINK;
         l = tile.links[l].next) {
        if (tile.links[l].edge == edge) {
            return true;
        }
    }

    return false;
}

}  // namespace skynet::navigation::nav_joins
