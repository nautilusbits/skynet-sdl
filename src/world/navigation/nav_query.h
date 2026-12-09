#pragma once

// Port of SkyNet.Game/Navigation/NavQuery.cs: questions to one NavMesh: the
// walkable point nearest a spot, a path as corners (string-pulled: straight legs
// between them), a straight walk along the surface. Holds its own search
// buffers, so one query per thread.

#include <cstdint>
#include <limits>
#include <memory>
#include <unordered_set>
#include <vector>

#include "retroeng/core/math.h"
#include "world/navigation/nav_agent.h"
#include "world/navigation/nav_mesh.h"

namespace skynet::navigation {

class NavQuery {
public:
    /// Polygons a path may cross; a longer one comes back partial.
    static constexpr int max_polys = 512;
    /// No node cap on a search.
    static constexpr int unlimited_nodes = std::numeric_limits<int>::max();
    static constexpr int max_corners = 128;
    /// The search box about an end, in agent sizes: ends a little off the mesh
    /// (feet in the air, an item on a ledge) still land on it; `wide` times
    /// wider as a last try.
    static constexpr float snap_across = 4.0f;
    static constexpr float snap_up = 2.0f;
    static constexpr float wide = 8.0f;

    explicit NavQuery(std::shared_ptr<const NavMesh> mesh);
    ~NavQuery();

    NavQuery(const NavQuery&) = delete;
    NavQuery& operator=(const NavQuery&) = delete;

    /// The mesh asked.
    const NavMesh& mesh() const { return *mesh_; }

    /// The mesh point nearest `point` within +- `extents`.
    bool nearest(const retroeng::Vec3& point, const retroeng::Vec3& extents,
                 retroeng::Vec3& on_mesh);

    /// The way from `from` to `to` into `corners` (cleared first): the snapped
    /// start, the turns, the end. `blocked`: polygons the path must not cross
    /// (poly_at); null: none. `max_nodes`: polygons the search may expand at
    /// most; more: it stops and the path leads to the nearest one reached
    /// (out_of_nodes). A search for a cut-off goal expands every polygon it
    /// can reach.
    PathResult find_path(const retroeng::Vec3& from, const retroeng::Vec3& to,
                         std::vector<retroeng::Vec3>& corners,
                         const std::vector<std::uint64_t>* blocked = nullptr,
                         int max_nodes = unlimited_nodes);

    /// Polygons the last capped find_path expanded.
    int nodes() const { return nodes_; }

    /// The last search hit its node cap before it ended: its result says
    /// nothing of the goal's reach.
    bool out_of_nodes() const { return out_of_nodes_; }

    /// The polygon a path to or from `point` starts or ends on (the search's
    /// own snap); 0 none.
    std::uint64_t end_poly(const retroeng::Vec3& point);

    /// Every polygon reachable from `starts` along the mesh's links (the
    /// one-way drops and climbs one way only): a goal on none is cut off from
    /// them.
    std::unordered_set<std::uint64_t> flood(
        const std::vector<retroeng::Vec3>& starts);

    /// A baked link (drop or climb) runs along `from`-`to` (a leg off a
    /// ledge).
    bool is_link(const retroeng::Vec3& from, const retroeng::Vec3& to) const;

    /// The polygon at `point` (an agent's size round it) and its surface
    /// there; 0 none.
    std::uint64_t poly_at(const retroeng::Vec3& point, retroeng::Vec3& on_mesh);

    /// Walks the surface from `from` towards `to`; true when an edge of the
    /// mesh stops it at `hit` (false: clear, hit = to).
    bool raycast(const retroeng::Vec3& from, const retroeng::Vec3& to,
                 retroeng::Vec3& hit);

private:
    /// The capped search's status (a dtStatus) into the buffer, `count`
    /// polygons.
    unsigned int sliced(std::uint64_t start_ref, std::uint64_t end_ref,
                        const float* start, const float* end,
                        int max_nodes_expanded, int& count);

    /// A path end on the mesh: near first, then `wide` times wider.
    bool snap_end(const retroeng::Vec3& point, std::uint64_t& poly,
                  retroeng::Vec3& on_mesh);
    bool snap(const retroeng::Vec3& point, const retroeng::Vec3& extents,
              std::uint64_t& poly, retroeng::Vec3& on_mesh);

    std::shared_ptr<const NavMesh> mesh_;
    int nodes_ = 0;
    bool out_of_nodes_ = false;
    /// The Detour query, and its search buffers.
    struct Detour;
    std::unique_ptr<Detour> detour_;
};

}  // namespace skynet::navigation
