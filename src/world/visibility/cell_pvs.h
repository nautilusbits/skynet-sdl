#pragma once

// Which floor cells of an indoor map can see which (a potentially visible
// set), baked from the static collision, so the robots no eye can see, nor
// their shadows, are not drawn (PvsView).
//
//   static collision (movers and breakables left out: doors count open)
//     --a ray down every probe_step--> floors with headroom
//     --cell x cell x cell boxes--> samples over each floor (feet .. head)
//     --rays between two cells' samples, the first clear one wins--> sees
//     --dilated by one cell--> rows, cached as <cache>/pvs/<name>.pvs
//
// Cells are keyed by the box their floor lies in; a point finds its cell in
// its own box or up to reach_down boxes below it, when the probe of its own
// square found a floor there (cell_at; else none: a lift's shaft or a mover's
// floor draws everything). Roofs under the open sky are no floors.

#include <cstdint>
#include <memory>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "retroeng/core/math.h"
#include "retroeng/physics/collision_world.h"

namespace skynet::visibility {

class CellPvs {
public:
    /// A cell's side (units), across and up.
    static constexpr float cell = 256.0f;
    /// The spacing of the floor probes (8 x 8 a cell).
    static constexpr float probe_step = 32.0f;
    /// No cell found: cell_at().
    static constexpr int none = -1;

    /// The cells of `world`'s floors and what each sees. Rays run on the
    /// shared job pool.
    static std::shared_ptr<const CellPvs> bake(
        retroeng::physics::CollisionWorld& world);

    /// bake(), cached as `name` in `cache_folder` (empty: never cached) and
    /// baked again when the collision changed (map, mods) or the format did;
    /// kept in memory for the run as well (a restart bakes nothing).
    static std::shared_ptr<const CellPvs> get(
        const std::string& name, retroeng::physics::CollisionWorld& world,
        const std::string& cache_folder);

    /// The file a name is cached as: `<cache_folder>/pvs/<name>.pvs`.
    static std::string path_of(const std::string& cache_folder,
                               const std::string& name);

    /// The cells baked.
    int count() const { return static_cast<int>(tops_.size()); }

    /// The cell a point at or a little over a floor stands in; none when
    /// no floor is under it or it floats far above the highest sample.
    int cell_at(const retroeng::Vec3& point) const;

    /// Whether anything in `from` may see anything in `to` (dilated).
    bool sees(int from, int to) const;

    /// A row's words: count() bits.
    int words() const { return words_; }

    /// Ors `from`'s row into `into` (words() words).
    void add_row(int from, std::vector<std::uint64_t>& into) const;

    /// Ors into `into` the cells of `from`'s row at most `reach` cells
    /// across and one up or down from it (a shadow's length round a corner).
    void add_near(int from, int reach, std::vector<std::uint64_t>& into) const;

    bool save(const std::string& path) const;
    /// Null when missing, unreadable or of another format.
    static std::shared_ptr<CellPvs> load(const std::string& path);

    /// The hash of the collision it was baked from (NavMesh::hash).
    std::uint64_t source() const { return source_; }

private:
    static std::int64_t key_of(int x, int y, int z);

    void index_keys();

    /// Whether the probe of the point's square met a floor in `box_y` (else
    /// it stands over a lift's shaft, a hole or a mover's floor).
    bool floor_near(const retroeng::Vec3& point, int box_y) const;

    /// The cells' keys (box of their floor), highest and lowest sample.
    std::vector<std::int64_t> keys_;
    std::vector<float> tops_;
    std::vector<float> bottoms_;
    std::unordered_map<std::int64_t, int> index_;
    /// The probe squares with a floor (key_of(square x, box y, square z)).
    std::unordered_set<std::int64_t> squares_;
    int words_ = 0;
    /// count() rows of words() words each.
    std::vector<std::uint64_t> rows_;
    std::uint64_t source_ = 0;
};

}  // namespace skynet::visibility
