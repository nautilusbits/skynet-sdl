// Port of SkyNet.Game/Navigation/NavQuery.cs: the Detour queries behind their
// own buffers (see nav_query.h).

#include "world/navigation/nav_query.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <utility>
#include <vector>

#include "DetourNavMesh.h"
#include "DetourNavMeshQuery.h"
#include "world/navigation/nav_recast.h"

namespace skynet::navigation {

namespace {

using retroeng::Vec3;

/// The search nodes one query may hold (Detour's pool; DotRecast's grows):
/// room for a pick's budget (BotTravel::pick_nodes) and the nodes it opens.
constexpr int max_nodes = 16384;

void to_detour(const Vec3& v, float* out) {
    out[0] = v.x;
    out[1] = v.y;
    out[2] = v.z;
}

Vec3 from_detour(const float* v) { return Vec3{v[0], v[1], v[2]}; }

/// The default filter less a list of polygons (a bot's legs it found it
/// cannot walk).
class BlockFilter : public dtQueryFilter {
public:
    const std::vector<std::uint64_t>* blocked = nullptr;

    bool passFilter(const dtPolyRef ref, const dtMeshTile* tile,
                    const dtPoly* poly) const override {
        if (blocked != nullptr &&
            std::find(blocked->begin(), blocked->end(),
                      static_cast<std::uint64_t>(ref)) != blocked->end()) {
            return false;
        }
        return dtQueryFilter::passFilter(ref, tile, poly);
    }
};

}  // namespace

struct NavQuery::Detour {
    dtNavMeshQuery* query = nullptr;
    dtQueryFilter filter;
    std::unique_ptr<BlockFilter> blocking;
    // Parentheses, not braces: braces with a count and a value would make a
    // two-element list, and Detour writes the whole buffer.
    std::vector<dtPolyRef> polys =
        std::vector<dtPolyRef>(static_cast<std::size_t>(max_polys), 0);
    std::vector<float> straight = std::vector<float>(
        static_cast<std::size_t>(max_corners) * 3, 0.0f);
    std::vector<unsigned char> flags =
        std::vector<unsigned char>(static_cast<std::size_t>(max_corners), 0);
    std::vector<dtPolyRef> refs =
        std::vector<dtPolyRef>(static_cast<std::size_t>(max_corners), 0);

    ~Detour() {
        if (query != nullptr) {
            dtFreeNavMeshQuery(query);
            query = nullptr;
        }
    }
};

NavQuery::NavQuery(std::shared_ptr<const NavMesh> mesh)
    : mesh_(std::move(mesh)), detour_(std::make_unique<Detour>()) {
    detour_->blocking = std::make_unique<BlockFilter>();
    if (mesh_ && mesh_->detour() && mesh_->detour()->mesh != nullptr) {
        detour_->query = dtAllocNavMeshQuery();
        if (detour_->query != nullptr &&
            dtStatusFailed(
                detour_->query->init(mesh_->detour()->mesh, max_nodes))) {
            dtFreeNavMeshQuery(detour_->query);
            detour_->query = nullptr;
        }
    }
}

NavQuery::~NavQuery() = default;

bool NavQuery::nearest(const Vec3& point, const Vec3& extents, Vec3& on_mesh) {
    std::uint64_t poly = 0;
    return snap(point, extents, poly, on_mesh);
}

PathResult NavQuery::find_path(const Vec3& from, const Vec3& to,
                               std::vector<Vec3>& corners,
                               const std::vector<std::uint64_t>* blocked,
                               int max_nodes_expanded) {
    corners.clear();
    nodes_ = 0;
    out_of_nodes_ = false;
    if (detour_->query == nullptr) {
        return PathResult::None;
    }

    detour_->blocking->blocked = blocked;

    std::uint64_t start_ref = 0;
    std::uint64_t end_ref = 0;
    Vec3 start;
    Vec3 end;
    if (!snap_end(from, start_ref, start) || !snap_end(to, end_ref, end)) {
        return PathResult::None;
    }

    float start_pos[3];
    float end_pos[3];
    to_detour(start, start_pos);
    to_detour(end, end_pos);

    int count = 0;
    const dtStatus status =
        max_nodes_expanded == unlimited_nodes
            ? detour_->query->findPath(
                  static_cast<dtPolyRef>(start_ref),
                  static_cast<dtPolyRef>(end_ref), start_pos, end_pos,
                  detour_->blocking.get(), detour_->polys.data(), &count,
                  max_polys)
            : sliced(start_ref, end_ref, start_pos, end_pos,
                     max_nodes_expanded, count);
    if (dtStatusFailed(status) || count == 0) {
        return PathResult::None;
    }

    // A partial path stops on the polygon nearest the goal: aim at its closest
    // point.
    const dtPolyRef goal = static_cast<dtPolyRef>(end_ref);
    const bool partial =
        dtStatusDetail(status, DT_PARTIAL_RESULT) ||
        detour_->polys[static_cast<std::size_t>(count) - 1] != goal;
    if (partial) {
        float near_point[3] = {0.0f, 0.0f, 0.0f};
        bool over = false;
        detour_->query->closestPointOnPoly(
            detour_->polys[static_cast<std::size_t>(count) - 1], end_pos,
            near_point, &over);
        end = from_detour(near_point);
        to_detour(end, end_pos);
    }

    int straight_count = 0;
    detour_->query->findStraightPath(
        start_pos, end_pos, detour_->polys.data(), count,
        detour_->straight.data(), detour_->flags.data(), detour_->refs.data(),
        &straight_count, max_corners, 0);
    corners.reserve(static_cast<std::size_t>(straight_count));
    for (int i = 0; i < straight_count; ++i) {
        corners.push_back(from_detour(
            detour_->straight.data() + static_cast<std::size_t>(i) * 3));
    }

    return partial ? PathResult::Partial : PathResult::Found;
}

unsigned int NavQuery::sliced(std::uint64_t start_ref, std::uint64_t end_ref,
                              const float* start, const float* end,
                              int max_nodes_expanded, int& count) {
    // Detour's sliced A* (its findPath's search, not bit for bit the same
    // path) with at most `max_nodes_expanded` polygons expanded.
    count = 0;
    dtStatus status = detour_->query->initSlicedFindPath(
        static_cast<dtPolyRef>(start_ref), static_cast<dtPolyRef>(end_ref),
        start, end, detour_->blocking.get(), 0);
    if (dtStatusInProgress(status)) {
        int done = 0;
        status = detour_->query->updateSlicedFindPath(max_nodes_expanded, &done);
        nodes_ = done;
        out_of_nodes_ = dtStatusInProgress(status);
    }

    if (dtStatusFailed(status)) {
        return status;
    }
    return detour_->query->finalizeSlicedFindPath(detour_->polys.data(), &count,
                                                  max_polys);
}

std::uint64_t NavQuery::end_poly(const Vec3& point) {
    std::uint64_t poly = 0;
    Vec3 on_mesh;
    return snap_end(point, poly, on_mesh) ? poly : 0;
}

std::unordered_set<std::uint64_t> NavQuery::flood(
    const std::vector<Vec3>& starts) {
    std::unordered_set<std::uint64_t> reached;
    std::vector<std::uint64_t> open;
    for (const Vec3& p : starts) {
        const std::uint64_t poly = end_poly(p);
        if (poly != 0 && reached.insert(poly).second) {
            open.push_back(poly);
        }
    }

    // Along every link out of each polygon reached.
    const dtNavMesh& nav = *mesh_->detour()->mesh;
    while (!open.empty()) {
        const dtPolyRef ref = static_cast<dtPolyRef>(open.back());
        open.pop_back();
        const dtMeshTile* tile = nullptr;
        const dtPoly* poly = nullptr;
        nav.getTileAndPolyByRefUnsafe(ref, &tile, &poly);
        for (unsigned int l = poly->firstLink; l != DT_NULL_LINK;
             l = tile->links[l].next) {
            const std::uint64_t next = tile->links[l].ref;
            if (next != 0 && reached.insert(next).second) {
                open.push_back(next);
            }
        }
    }

    return reached;
}

bool NavQuery::is_link(const Vec3& from, const Vec3& to) const {
    return mesh_->is_link(from, to, mesh_->agent().radius * 2.0f);
}

std::uint64_t NavQuery::poly_at(const Vec3& point, Vec3& on_mesh) {
    const NavAgent& a = mesh_->agent();
    std::uint64_t poly = 0;
    return snap(point, Vec3{a.radius, a.height, a.radius}, poly, on_mesh) ? poly
                                                                          : 0;
}

bool NavQuery::raycast(const Vec3& from, const Vec3& to, Vec3& hit) {
    hit = to;
    std::uint64_t start_ref = 0;
    Vec3 start;
    if (detour_->query == nullptr || !snap_end(from, start_ref, start)) {
        hit = from;
        return true;
    }

    float start_pos[3];
    float end_pos[3];
    to_detour(start, start_pos);
    to_detour(to, end_pos);

    dtRaycastHit ray{};
    ray.path = detour_->polys.data();
    ray.maxPath = max_polys;
    const dtStatus status = detour_->query->raycast(
        static_cast<dtPolyRef>(start_ref), start_pos, end_pos,
        &detour_->filter, 0, &ray);
    // No wall hit: t is FLT_MAX.
    if (dtStatusFailed(status) || ray.t >= 1.0f) {
        return false;
    }

    hit = retroeng::lerp(start, to, ray.t);
    return true;
}

bool NavQuery::snap_end(const Vec3& point, std::uint64_t& poly,
                        Vec3& on_mesh) {
    const NavAgent& agent = mesh_->agent();
    const Vec3 box{agent.radius * snap_across, agent.height * snap_up,
                   agent.radius * snap_across};
    if (snap(point, box, poly, on_mesh)) {
        return true;
    }
    return snap(point, box * wide, poly, on_mesh);
}

bool NavQuery::snap(const Vec3& point, const Vec3& extents,
                    std::uint64_t& poly, Vec3& on_mesh) {
    if (detour_->query == nullptr) {
        return false;
    }

    float centre[3];
    float half[3];
    to_detour(point, centre);
    to_detour(extents, half);

    dtPolyRef nearest_ref = 0;
    float nearest_point[3] = {point.x, point.y, point.z};
    const dtStatus status = detour_->query->findNearestPoly(
        centre, half, &detour_->filter, &nearest_ref, nearest_point);
    on_mesh = from_detour(nearest_point);
    poly = static_cast<std::uint64_t>(nearest_ref);
    return dtStatusSucceed(status) && nearest_ref != 0;
}

}  // namespace skynet::navigation
