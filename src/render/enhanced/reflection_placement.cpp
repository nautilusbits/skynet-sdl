// Port of SkyNet.Game/Enhanced/ReflectionPlacement.cs (see the header).

#include "render/enhanced/reflection_placement.h"

#include <algorithm>
#include <cmath>
#include <limits>

#include "world/baking/map_block.h"

namespace skynet::enhanced {

namespace {

using retroeng::Vec2;
using retroeng::render::Bounds;
using retroeng::render::ProbeCapture;
using retroeng::render::Vertex;
using Face = ReflectionPlacement::Face;

constexpr int iterations = 12;
/// A normal shorter than this has no side.
constexpr float no_normal = 1e-12f;

Vec2 plan(const Vec3& p) { return {p.x, p.z}; }

/// A floor's place in the clustering: plan, and height level_weight times.
Vec3 key(const Vec3& p) {
    return {p.x, p.y * ReflectionPlacement::level_weight, p.z};
}

/// The floors' area, summed in double (LINQ's float Sum).
float area_of(const std::vector<Face>& faces) {
    double sum = 0.0;
    for (const Face& f : faces) {
        sum += f.area;
    }
    return static_cast<float>(sum);
}

/// The floors' centre of area in clustering space.
Vec3 centre_of(const std::vector<Face>& faces, float area) {
    Vec3 sum;
    for (const Face& f : faces) {
        sum = sum + key(f.centre) * f.area;
    }
    return sum / area;
}

std::pair<Vec2, Vec2> plan_box(const std::vector<Face>& faces) {
    constexpr float big = std::numeric_limits<float>::max();
    Vec2 min{big, big};
    Vec2 max{-big, -big};
    for (const Face& f : faces) {
        const Vec2 lo = plan(f.min);
        const Vec2 hi = plan(f.max);
        min = {std::min(min.x, lo.x), std::min(min.y, lo.y)};
        max = {std::max(max.x, hi.x), std::max(max.y, hi.y)};
    }
    return {min, max};
}

/// Each floor to its nearest centre.
std::vector<std::vector<Face>> assign(const std::vector<Face>& floors,
                                      const std::vector<Vec3>& centres) {
    std::vector<std::vector<Face>> groups(centres.size());
    for (const Face& f : floors) {
        const Vec3 p = key(f.centre);
        std::size_t best = 0;
        for (std::size_t c = 1; c < centres.size(); ++c) {
            if (retroeng::distance_squared(centres[c], p) <
                retroeng::distance_squared(centres[best], p)) {
                best = c;
            }
        }
        groups[best].push_back(f);
    }
    return groups;
}

/// Weighted k-means (height scaled): seeds the largest floor, then the
/// farthest from those so far.
std::vector<std::vector<Face>> cluster(const std::vector<Face>& floors, int k) {
    std::size_t largest = 0;
    for (std::size_t i = 1; i < floors.size(); ++i) {
        if (floors[i].area > floors[largest].area) {
            largest = i;
        }
    }
    std::vector<Vec3> centres{key(floors[largest].centre)};
    while (static_cast<int>(centres.size()) < k) {
        std::size_t farthest = 0;
        float farthest_distance = -1.0f;
        for (std::size_t i = 0; i < floors.size(); ++i) {
            float nearest = std::numeric_limits<float>::max();
            for (const Vec3& c : centres) {
                nearest = std::min(nearest,
                                   retroeng::distance_squared(c, key(floors[i].centre)));
            }
            if (nearest > farthest_distance) {
                farthest_distance = nearest;
                farthest = i;
            }
        }
        centres.push_back(key(floors[farthest].centre));
    }

    std::vector<std::vector<Face>> groups;
    for (int i = 0; i < iterations; ++i) {
        groups = assign(floors, centres);
        for (int c = 0; c < k; ++c) {
            const float area = area_of(groups[c]);
            if (area > 0.0f) {
                centres[c] = centre_of(groups[c], area);
            }
        }
    }
    return groups;
}

/// The lowest ceiling over the spot (an eye up at least); else a default
/// room.
float ceiling_over(const std::vector<Face>& ceilings, const Vec2& spot, float floor) {
    float best = floor + ReflectionPlacement::default_height;
    bool found = false;
    for (const Face& c : ceilings) {
        if (spot.x < c.min.x || spot.x > c.max.x || spot.y < c.min.z ||
            spot.y > c.max.z || c.centre.y < floor + ReflectionPlacement::eye_height) {
            continue;
        }
        best = found ? std::min(best, c.centre.y) : c.centre.y;
        found = true;
    }
    return best;
}

/// A cluster's probe: an eye over the floor nearest its centre of floor area;
/// its floors' box from the lowest floor to the ceiling over the probe.
ProbeCapture probe_of(const std::vector<Face>& floors,
                      const std::vector<Face>& ceilings, ProbeSite site, float far) {
    const auto [min, max] = plan_box(floors);
    const Vec3 centre = centre_of(floors, area_of(floors));
    std::size_t under = 0;
    for (std::size_t i = 1; i < floors.size(); ++i) {
        if (retroeng::distance_squared(key(floors[i].centre), centre) <
            retroeng::distance_squared(key(floors[under].centre), centre)) {
            under = i;
        }
    }

    const bool outdoor = site == ProbeSite::Outdoor;
    const float floor = floors[under].centre.y;
    const Vec2 spot = plan(floors[under].centre);
    const float ceiling = outdoor ? floor + ReflectionPlacement::default_height
                                  : ceiling_over(ceilings, spot, floor);
    const float margin = outdoor ? ReflectionPlacement::outdoor_margin
                                 : ReflectionPlacement::interior_margin;
    float top = ceiling;
    float bottom = std::numeric_limits<float>::max();
    for (const Face& f : floors) {
        top = std::max(top, f.max.y);
        bottom = std::min(bottom, f.min.y);
    }

    const Bounds box(Vec3{min.x - margin, bottom - margin, min.y - margin},
                     Vec3{max.x + margin, top + margin, max.y + margin});
    const float eye = std::min(floor + ReflectionPlacement::eye_height,
                               (floor + ceiling) * 0.5f);
    ProbeCapture capture(Vec3{spot.x, eye, spot.y}, box);
    capture.projection = box;
    capture.size = ReflectionPlacement::size;
    capture.near = ReflectionPlacement::near;
    capture.far = far;
    return capture;
}

}  // namespace

std::vector<ProbeCapture> ReflectionPlacement::of(const baking::MapBlock& block,
                                                  ProbeSite site, float far) {
    const Faces found = faces(block.world);
    return place(found.floors, found.ceilings, site, far);
}

std::vector<ProbeCapture> ReflectionPlacement::place(const std::vector<Face>& floors,
                                                     const std::vector<Face>& ceilings,
                                                     ProbeSite site, float far) {
    std::vector<ProbeCapture> probes;
    if (floors.empty()) {
        return probes;
    }

    const int k = std::min(count(floors, site), static_cast<int>(floors.size()));
    for (const std::vector<Face>& members : cluster(floors, k)) {
        if (!members.empty()) {
            probes.push_back(probe_of(members, ceilings, site, far));
        }
    }
    return probes;
}

int ReflectionPlacement::count(const std::vector<Face>& floors, ProbeSite site) {
    if (site == ProbeSite::Outdoor) {
        const auto [min, max] = plan_box(floors);
        const Vec2 size = max - min;
        return std::max(size.x, size.y) > outdoor_split ? max_outdoor_probes : 1;
    }

    const float area = area_of(floors);
    return std::clamp(static_cast<int>(std::nearbyint(area / room_area)), 1,
                      max_probes);
}

ReflectionPlacement::Faces ReflectionPlacement::faces(
    const std::vector<baking::BlockBucket>& world) {
    Faces out;
    for (const baking::BlockBucket& bucket : world) {
        const std::vector<Vertex>& v = bucket.vertices;
        const std::vector<std::uint32_t>& ix = bucket.indices;
        for (std::size_t t = 0; t + 2 < ix.size(); t += 3) {
            const Vertex& a = v[ix[t]];
            const Vertex& b = v[ix[t + 1]];
            const Vertex& c = v[ix[t + 2]];
            const Vec3 normal = Vertex::unpack_normal(a.normal) +
                                Vertex::unpack_normal(b.normal) +
                                Vertex::unpack_normal(c.normal);
            if (normal.length_squared() < no_normal) {
                continue;
            }

            const float y = retroeng::normalize(normal).y;
            const float area =
                retroeng::cross(b.position - a.position, c.position - a.position)
                    .length() *
                0.5f;
            if (area <= 0.0f || std::fabs(y) < floor_normal_y) {
                continue;
            }

            const Face face{(a.position + b.position + c.position) / 3.0f, area,
                            retroeng::min(a.position, retroeng::min(b.position, c.position)),
                            retroeng::max(a.position, retroeng::max(b.position, c.position))};
            (y > 0.0f ? out.floors : out.ceilings).push_back(face);
        }
    }
    return out;
}

}  // namespace skynet::enhanced
