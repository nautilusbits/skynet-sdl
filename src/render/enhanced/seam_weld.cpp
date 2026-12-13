#include "render/enhanced/seam_weld.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <map>
#include <numeric>
#include <optional>
#include <set>
#include <tuple>
#include <utility>

#include "retroeng/core/math.h"

namespace skynet::enhanced {

using baking::BlockBucket;
using baking::BlockPiece;
using retroeng::Vec3;

namespace {

/// A corner's place: the baked corners lie on whole units (MapBaker rounds).
using Place = std::tuple<int, int, int>;

Place place_of(const Vec3& p) {
    return Place{static_cast<int>(std::nearbyint(p.x)),
                 static_cast<int>(std::nearbyint(p.y)),
                 static_cast<int>(std::nearbyint(p.z))};
}

/// An open edge, as its triangle runs it: from place `from` to `to`.
struct OpenEdge {
    int from = 0;
    int to = 0;
};

/// Union-find over the places a weld joins.
class Groups {
public:
    explicit Groups(std::size_t count) : parent_(count) {
        std::iota(parent_.begin(), parent_.end(), 0);
    }

    int find(int i) {
        while (parent_[static_cast<std::size_t>(i)] != i) {
            int& up = parent_[static_cast<std::size_t>(i)];
            up = parent_[static_cast<std::size_t>(up)];
            i = up;
        }
        return i;
    }

    void join(int a, int b) {
        a = find(a);
        b = find(b);
        if (a != b) {
            parent_[static_cast<std::size_t>(std::max(a, b))] = std::min(a, b);
        }
    }

private:
    std::vector<int> parent_;
};

/// Every corner's place index, per bucket and vertex; `places` gets each
/// place's position.
std::vector<std::vector<int>> index_places(
    const std::vector<BlockBucket>& buckets, std::vector<Vec3>& places) {
    std::map<Place, int> ids;
    std::vector<std::vector<int>> result(buckets.size());
    for (std::size_t b = 0; b < buckets.size(); ++b) {
        result[b].reserve(buckets[b].vertices.size());
        for (const auto& vertex : buckets[b].vertices) {
            const auto [it, added] = ids.emplace(
                place_of(vertex.position), static_cast<int>(places.size()));
            if (added) {
                places.push_back(vertex.position);
            }
            result[b].push_back(it->second);
        }
    }
    return result;
}

/// The edges one triangle uses, in that triangle's direction.
std::vector<OpenEdge> open_edges(const std::vector<BlockBucket>& buckets,
                                 const std::vector<std::vector<int>>& ids) {
    // Keyed by the lower place first; the count and the first direction met.
    std::map<std::pair<int, int>, std::pair<int, OpenEdge>> uses;
    for (std::size_t b = 0; b < buckets.size(); ++b) {
        const std::vector<std::uint32_t>& indices = buckets[b].indices;
        for (std::size_t i = 0; i + 2 < indices.size(); i += 3) {
            for (std::size_t k = 0; k < 3; ++k) {
                const int from = ids[b][indices[i + k]];
                const int to = ids[b][indices[i + (k + 1) % 3]];
                if (from == to) {
                    continue;
                }
                auto& use = uses[{std::min(from, to), std::max(from, to)}];
                if (use.first++ == 0) {
                    use.second = OpenEdge{from, to};
                }
            }
        }
    }

    std::vector<OpenEdge> result;
    for (const auto& [key, use] : uses) {
        if (use.first == 1) {
            result.push_back(use.second);
        }
    }
    return result;
}

bool within(const Vec3& a, const Vec3& b) {
    return retroeng::distance(a, b) <= SeamWeld::reach;
}

/// The open-edge pairs forming a seam (see the header), their corners joined
/// in `groups`. Edges are bucketed by their middle's reach-sized cell.
void join_seams(const std::vector<OpenEdge>& edges,
                const std::vector<Vec3>& places, Groups& groups) {
    const auto cell_of = [](const Vec3& p) {
        return std::tuple<int, int, int>{
            static_cast<int>(std::floor(p.x / SeamWeld::reach)),
            static_cast<int>(std::floor(p.y / SeamWeld::reach)),
            static_cast<int>(std::floor(p.z / SeamWeld::reach))};
    };
    const auto middle = [&places](const OpenEdge& e) {
        const Vec3& a = places[static_cast<std::size_t>(e.from)];
        const Vec3& b = places[static_cast<std::size_t>(e.to)];
        return Vec3{(a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f, (a.z + b.z) * 0.5f};
    };

    std::map<std::tuple<int, int, int>, std::vector<std::size_t>> cells;
    for (std::size_t i = 0; i < edges.size(); ++i) {
        cells[cell_of(middle(edges[i]))].push_back(i);
    }

    // Seam partners' middles lie within `reach` too: the 27 cells around.
    for (std::size_t i = 0; i < edges.size(); ++i) {
        const OpenEdge& e = edges[i];
        const auto [cx, cy, cz] = cell_of(middle(e));
        for (int dx = -1; dx <= 1; ++dx) {
            for (int dy = -1; dy <= 1; ++dy) {
                for (int dz = -1; dz <= 1; ++dz) {
                    const auto found = cells.find({cx + dx, cy + dy, cz + dz});
                    if (found == cells.end()) {
                        continue;
                    }
                    for (const std::size_t j : found->second) {
                        if (j <= i) {
                            continue;
                        }

                        // Running the other way: e.from meets o.to.
                        const OpenEdge& o = edges[j];
                        if (e.from == o.to || e.to == o.from ||
                            e.from == o.from || e.to == o.to) {
                            continue;
                        }
                        const auto at = [&places](int p) -> const Vec3& {
                            return places[static_cast<std::size_t>(p)];
                        };
                        if (!within(at(e.from), at(o.to)) ||
                            !within(at(e.to), at(o.from))) {
                            continue;
                        }
                        groups.join(e.from, o.to);
                        groups.join(e.to, o.from);
                    }
                }
            }
        }
    }
}

/// The groups holding both ends of a triangle's edge: welding them would fold
/// that triangle flat (a sliver thinner than `reach`).
std::set<int> folding(const std::vector<BlockBucket>& buckets,
                      const std::vector<std::vector<int>>& ids, Groups& groups) {
    std::set<int> result;
    for (std::size_t b = 0; b < buckets.size(); ++b) {
        const std::vector<std::uint32_t>& indices = buckets[b].indices;
        for (std::size_t i = 0; i + 2 < indices.size(); i += 3) {
            for (std::size_t k = 0; k < 3; ++k) {
                const int from = ids[b][indices[i + k]];
                const int to = ids[b][indices[i + (k + 1) % 3]];
                if (from != to && groups.find(from) == groups.find(to)) {
                    result.insert(groups.find(from));
                }
            }
        }
    }
    return result;
}

/// Each joined place's new position: its group's middle. A group wider than
/// `reach` (a chain of seams) or in `kept` stays where it is.
std::vector<std::optional<Vec3>> targets(const std::vector<Vec3>& places,
                                         Groups& groups,
                                         const std::set<int>& kept) {
    std::map<int, std::vector<int>> members;
    for (std::size_t i = 0; i < places.size(); ++i) {
        members[groups.find(static_cast<int>(i))].push_back(static_cast<int>(i));
    }

    std::vector<std::optional<Vec3>> result(places.size());
    for (const auto& [root, group] : members) {
        if (group.size() < 2 || kept.count(root) > 0) {
            continue;
        }
        Vec3 sum{0.0f, 0.0f, 0.0f};
        for (const int p : group) {
            sum = sum + places[static_cast<std::size_t>(p)];
        }
        const Vec3 centre = sum * (1.0f / static_cast<float>(group.size()));
        bool tight = true;
        for (const int p : group) {
            tight &= within(places[static_cast<std::size_t>(p)], centre);
        }
        if (!tight) {
            continue;
        }
        for (const int p : group) {
            result[static_cast<std::size_t>(p)] = centre;
        }
    }
    return result;
}

/// Grows `piece`'s box over `p`.
void grow(BlockPiece& piece, const Vec3& p) {
    piece.min = Vec3{std::min(piece.min.x, p.x), std::min(piece.min.y, p.y),
                     std::min(piece.min.z, p.z)};
    piece.max = Vec3{std::max(piece.max.x, p.x), std::max(piece.max.y, p.y),
                     std::max(piece.max.z, p.z)};
}

}  // namespace

SeamWeld::Result SeamWeld::weld(const std::vector<BlockBucket>& buckets) {
    Result result{buckets, 0};

    std::vector<Vec3> places;
    const std::vector<std::vector<int>> ids = index_places(buckets, places);
    Groups groups(places.size());
    join_seams(open_edges(buckets, ids), places, groups);
    const std::vector<std::optional<Vec3>> moved =
        targets(places, groups, folding(buckets, ids, groups));
    for (const auto& target : moved) {
        result.moved += target ? 1 : 0;
    }
    if (result.moved == 0) {
        return result;
    }

    // Every corner at a moved place moves; the pieces' boxes follow so culling
    // keeps them.
    for (std::size_t b = 0; b < result.buckets.size(); ++b) {
        BlockBucket& bucket = result.buckets[b];
        for (std::size_t v = 0; v < bucket.vertices.size(); ++v) {
            const auto& target = moved[static_cast<std::size_t>(ids[b][v])];
            if (target) {
                bucket.vertices[v].position = *target;
            }
        }
        for (BlockPiece& piece : bucket.pieces) {
            for (int i = piece.first; i < piece.first + piece.count; ++i) {
                grow(piece, bucket.vertices[bucket.indices[
                                static_cast<std::size_t>(i)]].position);
            }
        }
    }
    return result;
}

}  // namespace skynet::enhanced
