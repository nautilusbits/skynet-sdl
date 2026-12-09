#include "world/baking/mover_faces.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <utility>

namespace skynet::baking {

namespace {

/// Faces this close to one plane (world units) share it for the depth buffer.
constexpr float coplanar = 0.25f;

/// Normals at least this aligned (cosine) face the same way.
constexpr float parallel = 0.999f;

/// Faces must cover each other by more than this (world units, across every
/// edge) to show a fight; neighbours that only touch along an edge don't.
constexpr float min_cover = 0.5f;

/// Below this squared length a cross product is degenerate.
constexpr float degenerate = 1e-6f;

struct Face {
    Vec3 a, b, c, normal, min, max;

    Vec3 centre() const { return (a + b + c) / 3.0f; }
};

/// A triangle as a face; nullopt when degenerate.
std::optional<Face> face_of(const Vec3& a, const Vec3& b, const Vec3& c,
                            std::uint32_t packed) {
    Vec3 n = cross(b - a, c - a);
    if (n.length_squared() < degenerate) {
        return std::nullopt;
    }

    // The outward side: the stored normal's, should the winding disagree.
    n = normalize(n);
    if (packed != 0 && dot(n, Vertex::unpack_normal(packed)) < 0.0f) {
        n = -n;
    }

    return Face{a, b, c, n, min(min(a, b), c), max(max(a, b), c)};
}

/// A face and where it sits (bucket, first index).
struct Placed {
    Face face;
    std::size_t bucket = 0;
    std::size_t first = 0;
};

/// The buckets' triangles as faces, with where each sits.
std::vector<Placed> faces_of(const std::vector<BlockBucket>& buckets) {
    std::vector<Placed> result;
    for (std::size_t b = 0; b < buckets.size(); ++b) {
        const std::vector<Vertex>& v = buckets[b].vertices;
        const std::vector<std::uint32_t>& ix = buckets[b].indices;
        for (std::size_t i = 0; i + 2 < ix.size(); i += 3) {
            const std::optional<Face> face =
                face_of(v[ix[i]].position, v[ix[i + 1]].position,
                        v[ix[i + 2]].position, v[ix[i]].normal);
            if (face) {
                result.push_back(Placed{*face, b, i});
            }
        }
    }
    return result;
}

bool touches(const Face& f, const Vec3& lo, const Vec3& hi) {
    return f.max.x >= lo.x && f.min.x <= hi.x && f.max.y >= lo.y &&
           f.min.y <= hi.y && f.max.z >= lo.z && f.min.z <= hi.z;
}

std::pair<float, float> extent(const Face& f, const Vec3& axis) {
    const float a = dot(f.a, axis);
    const float b = dot(f.b, axis);
    const float c = dot(f.c, axis);
    return {std::min(a, std::min(b, c)), std::max(a, std::max(b, c))};
}

/// Whether two faces on one plane overlap by more than min_cover across each
/// of their edges (separating axes in the plane).
bool covers(const Face& a, const Face& b) {
    const std::array<Vec3, 6> edges = {a.b - a.a, a.c - a.b, a.a - a.c,
                                       b.b - b.a, b.c - b.b, b.a - b.c};
    for (const Vec3& edge : edges) {
        Vec3 axis = cross(a.normal, edge);
        if (axis.length_squared() < degenerate) {
            continue;
        }

        axis = normalize(axis);
        const auto [a_min, a_max] = extent(a, axis);
        const auto [b_min, b_max] = extent(b, axis);
        if (std::min(a_max, b_max) - std::max(a_min, b_min) <= min_cover) {
            return false;
        }
    }
    return true;
}

bool same_plane(const Face& a, const Face& b) {
    return dot(a.normal, b.normal) >= parallel &&
           std::fabs(dot(b.centre() - a.centre(), a.normal)) <= coplanar;
}

Face moved(const Face& f, const Vec3& by) {
    return Face{f.a + by, f.b + by, f.c + by, f.normal, f.min + by, f.max + by};
}

/// How far `other` lies in front of `face` when the two share a plane, face
/// the same way and cover each other; nullopt otherwise.
std::optional<float> fights(const Face& face, const Face& other) {
    if (dot(face.normal, other.normal) < parallel) {
        return std::nullopt;
    }

    const Vec3 pad{coplanar, coplanar, coplanar};
    const float ahead = dot(other.centre() - face.centre(), face.normal);
    if (std::fabs(ahead) > coplanar ||
        !touches(other, face.min - pad, face.max + pad)) {
        return std::nullopt;
    }

    return covers(face, other) ? std::optional<float>(ahead) : std::nullopt;
}

/// The move that puts `face` gap in front of every world face it fights
/// anywhere along its path; nullopt when it fights none.
std::optional<float> need_of(const Face& face, const std::vector<Vec3>& path,
                             const std::vector<Face>& world) {
    std::optional<float> need;
    for (const Vec3& at : path) {
        const Face here = moved(face, at);
        for (const Face& other : world) {
            const std::optional<float> ahead = fights(here, other);
            if (ahead) {
                need = std::max(need.value_or(0.0f), *ahead + MoverFaces::gap);
            }
        }
    }
    return need;
}

/// A stage with every face on a fighting plane moved in front of the world
/// faces it fights.
std::vector<BlockBucket> lift(const std::vector<BlockBucket>& stage,
                              const std::vector<Vec3>& path,
                              const std::vector<Face>& world) {
    const std::vector<Placed> own = faces_of(stage);
    if (own.empty()) {
        return stage;
    }

    // Only the world faces near the travel's box can fight.
    Vec3 lo = own[0].face.min;
    Vec3 hi = own[0].face.max;
    for (const Placed& p : own) {
        lo = min(lo, p.face.min);
        hi = max(hi, p.face.max);
    }
    Vec3 travel_lo = lo;
    Vec3 travel_hi = hi;
    for (const Vec3& at : path) {
        travel_lo = min(travel_lo, lo + at);
        travel_hi = max(travel_hi, hi + at);
    }
    const Vec3 pad{coplanar, coplanar, coplanar};
    std::vector<Face> near;
    for (const Face& f : world) {
        if (touches(f, travel_lo - pad, travel_hi + pad)) {
            near.push_back(f);
        }
    }

    // How far each face must move to clear what it fights.
    std::vector<std::optional<float>> need;
    need.reserve(own.size());
    bool any = false;
    for (const Placed& p : own) {
        need.push_back(need_of(p.face, path, near));
        any = any || need.back().has_value();
    }
    if (!any) {
        return stage;
    }

    // Every face on a fighting plane moves with it: no step across one flat
    // side of the door.
    std::vector<float> amount(own.size(), 0.0f);
    for (std::size_t i = 0; i < own.size(); ++i) {
        if (!need[i]) {
            continue;
        }
        for (std::size_t j = 0; j < own.size(); ++j) {
            if (same_plane(own[i].face, own[j].face)) {
                amount[j] = std::max(amount[j], *need[i]);
            }
        }
    }

    // A face owns its corners (no corner is shared between faces), so each
    // moves once.
    std::vector<BlockBucket> result = stage;
    for (std::size_t i = 0; i < own.size(); ++i) {
        if (amount[i] <= 0.0f) {
            continue;
        }

        const Vec3 by = own[i].face.normal * amount[i];
        const BlockBucket& source = stage[own[i].bucket];
        for (std::size_t k = 0; k < 3; ++k) {
            const std::uint32_t index = source.indices[own[i].first + k];
            result[own[i].bucket].vertices[index].position =
                source.vertices[index].position + by;
        }
    }
    return result;
}

}  // namespace

std::vector<BlockDynamic> MoverFaces::separate(
    const std::vector<BlockBucket>& world,
    const std::vector<MoverPath>& dynamic) {
    std::vector<Face> walls;
    for (const Placed& p : faces_of(world)) {
        walls.push_back(p.face);
    }

    std::vector<BlockDynamic> result;
    result.reserve(dynamic.size());
    for (const MoverPath& d : dynamic) {
        BlockDynamic mesh{d.mesh.offset, {}};
        mesh.stages.reserve(d.mesh.stages.size());
        for (const auto& stage : d.mesh.stages) {
            if (!stage) {
                mesh.stages.push_back(std::nullopt);
                continue;
            }
            mesh.stages.push_back(lift(*stage, d.path, walls));
        }
        result.push_back(std::move(mesh));
    }
    return result;
}

}  // namespace skynet::baking
