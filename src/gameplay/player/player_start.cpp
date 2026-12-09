#include "gameplay/player/player_start.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <optional>
#include <vector>

#include "formats/map_file.h"
#include "formats/wld_terrain.h"
#include "gameplay/player/player_controller.h"
#include "retroeng/physics/intersect.h"

namespace skynet {

using retroeng::Vec3;
using retroeng::physics::Box;
using retroeng::physics::CollisionWorld;
using retroeng::physics::Hit;
using retroeng::physics::SphereBody;
using retroeng::physics::Triangle;
using skynet::formats::MapEntity;
using skynet::formats::MapEntityVariant;
using skynet::formats::MapFile;
using skynet::formats::WldTerrain;

namespace {

constexpr float tau = 6.283185307179586476925286766559f;
constexpr float chest_height = 60.0f;

/// How far below a blocked marker its floor is looked for.
constexpr float floor_reach = 120.0f;

/// How far over the feet DOS looks for the floor: 0x4B over the marker, whose
/// feet sit 0x10 under it.
constexpr float floor_rise = 0x4B + 0x10;

/// How far under the feet the floor is looked for.
constexpr float ground_reach = 4096.0f;

/// The Godot port's search rings around the spawn marker, nearest first.
constexpr std::array<float, 7> k_rings{0.0f, 50.0f, 100.0f, 200.0f,
                                       320.0f, 460.0f, 640.0f};

/// The spawn sets a map without marker 0 may start at: 10-99 (below 10 sit
/// the start, robot, radiation, music and compass markers), less the border
/// boxes 30-39.
constexpr int first_spawn_set = 10;
constexpr int last_spawn_set = 99;
constexpr int border_first = 30;
constexpr int border_last = 39;

/// The lowest spawn set the map holds, nullopt when none.
std::optional<int> first_set(const MapFile& map) {
    std::optional<int> best;
    for (const MapEntity& entity : map.entities()) {
        const int type = entity.marker_type;
        if (entity.variant() != MapEntityVariant::Sprite ||
            !entity.is_marker() || type < first_spawn_set ||
            type > last_spawn_set ||
            (type >= border_first && type <= border_last)) {
            continue;
        }
        if (!best || type < *best) {
            best = type;
        }
    }
    return best;
}

/// A marker's feet: the map's floor level plus 0x10, in the level's axes.
Vec3 marker_feet(const MapEntity& entity) {
    return Vec3{static_cast<float>(entity.x),
                -static_cast<float>(entity.y + 0x10),
                -static_cast<float>(entity.z)};
}

/// The yaw towards the nearest of `facing`, 0 when there is none or it is
/// straight above or below.
float facing_yaw(const std::vector<Vec3>& facing, const Vec3& feet) {
    if (facing.empty()) {
        return 0.0f;
    }

    float best = std::numeric_limits<float>::max();
    Vec3 nearest;
    for (const Vec3& candidate : facing) {
        const float distance = (candidate - feet).length_squared();
        if (distance < best) {
            best = distance;
            nearest = candidate;
        }
    }

    const Vec3 d = nearest - feet;
    if (std::hypot(d.x, d.z) > 0.1f) {
        return std::atan2(-d.x, -d.z);
    }
    return 0.0f;
}

/// Lifts the feet out of the terrain.
void lift_over_ground(Vec3& feet, const WldTerrain* wld) {
    if (wld == nullptr) {
        return;
    }
    const float ground = static_cast<float>(wld->height_at(feet.x, -feet.z));
    if (feet.y < ground + PlayerStart::ground_lift) {
        feet.y = ground + PlayerStart::ground_lift;
    }
}

PlayerStartPosition start_at(Vec3 feet, const std::vector<Vec3>& facing,
                             const WldTerrain* wld) {
    const float yaw = facing_yaw(facing, feet);
    lift_over_ground(feet, wld);
    return PlayerStartPosition{feet, yaw, true};
}

/// The first floor straight down from `top` within `reach`: only faces that
/// look up count, as in DOS's floor search (v1.01 FUN_00138ebf), so the back
/// of a ceiling is none (MAP.286's start, 88 units under one).
std::optional<Vec3> floor_under(CollisionWorld& world, const Vec3& top,
                                float reach) {
    const Vec3 side{1.0f, 0.0f, 1.0f};
    std::vector<Triangle> near;
    world.gather(Box{top - side - Vec3{0.0f, reach, 0.0f}, top + side}, near);

    std::optional<float> best;
    for (const Triangle& tri : near) {
        float d = 0.0f;
        if (tri.cross().y <= 0.0f ||
            !retroeng::physics::intersect::ray(top, -Vec3::unit_y(), tri, d) ||
            d > reach || (best && d >= *best)) {
            continue;
        }
        best = d;
    }

    if (!best) {
        return std::nullopt;
    }
    return top - Vec3{0.0f, *best, 0.0f};
}

}  // namespace

PlayerStartPosition PlayerStart::find(const MapFile& map,
                                      const WldTerrain* wld) {
    std::optional<Vec3> start;
    std::vector<Vec3> facing;
    Vec3 sum;
    int meshes = 0;

    for (const MapEntity& entity : map.entities()) {
        if (entity.variant() == MapEntityVariant::Sprite &&
            entity.marker_type == 0) {
            if (!start) {
                start = marker_feet(entity);
            }
        } else if (entity.variant() == MapEntityVariant::Sprite &&
                   entity.marker_type == 1) {
            facing.push_back(marker_feet(entity));
        } else if (entity.variant() == MapEntityVariant::Mesh) {
            sum += Vec3{static_cast<float>(entity.x),
                        -static_cast<float>(entity.y),
                        -static_cast<float>(entity.z)};
            ++meshes;
        }
    }

    // No marker 0 (MAP.251): where a doorway brings him in. DOS never
    // starts such a map; `map 251` stood him on the roof over its middle.
    const std::optional<int> set = start ? std::nullopt : first_set(map);
    if (set) {
        return find(map, wld, *set);
    }

    if (!start) {
        const Vec3 centre =
            meshes > 0
                ? sum / static_cast<float>(meshes)
                : Vec3{128.0f * 256.0f, 0.0f,
                       128.0f * 256.0f -
                           static_cast<float>(WldTerrain::z_flip_k)};
        const float ground =
            wld != nullptr ? static_cast<float>(wld->height_at(centre.x, -centre.z))
                           : centre.y;
        return PlayerStartPosition{Vec3{centre.x, ground + 1000.0f, centre.z},
                                   0.0f, false};
    }

    return start_at(*start, facing, wld);
}

PlayerStartPosition PlayerStart::find(const MapFile& map,
                                      const WldTerrain* wld, int marker_set) {
    if (marker_set <= 0) {
        return find(map, wld);
    }

    std::optional<Vec3> at;
    std::vector<Vec3> facing;
    for (const MapEntity& entity : map.entities()) {
        if (entity.variant() != MapEntityVariant::Sprite ||
            !entity.is_marker()) {
            continue;
        }

        if (entity.marker_type == marker_set) {
            if (!at) {
                at = marker_feet(entity);
            }
        } else if (entity.marker_type == marker_set + 1) {
            facing.push_back(marker_feet(entity));
        }
    }

    if (!at) {
        return find(map, wld);
    }
    return start_at(*at, facing, wld);
}

Vec3 PlayerStart::clear(CollisionWorld& world, const SphereBody& body,
                        const Vec3& feet) {
    const Vec3 chest{0.0f, chest_height, 0.0f};
    const Vec3 above{0.0f, 1.0f, 0.0f};

    // A marker floating over its floor may clip a low ceiling (FS MAP.050 set
    // 12, a pipe mouth over walk-on pad SEWRENTR). DOS drops the soldier
    // straight down there, so try the floor below before moving him sideways
    // off the pad.
    retroeng::physics::Hit floor;
    if (world.overlaps(body, feet + above) &&
        world.raycast(feet, Vec3{0.0f, -1.0f, 0.0f}, floor_reach, floor) &&
        !world.overlaps(body, floor.point + above)) {
        return floor.point;
    }

    for (const float ring : k_rings) {
        const int steps = ring < 1.0f ? 1 : 12;
        for (int i = 0; i < steps; ++i) {
            const float angle = tau * static_cast<float>(i) /
                                static_cast<float>(steps);
            const Vec3 p =
                feet + Vec3{std::cos(angle) * ring, 0.0f, std::sin(angle) * ring};
            if (world.overlaps(body, p + above)) {
                continue;
            }

            if (ring > 0.0f) {
                const Vec3 to = p - feet;
                Hit hit;
                if (world.raycast(feet + chest, to, to.length(), hit)) {
                    continue;
                }
                if (!world.raycast(p + chest, -Vec3::unit_y(), 460.0f, hit)) {
                    continue;
                }
            }

            return p;
        }
    }

    return feet;
}

Vec3 PlayerStart::raise(CollisionWorld& world, const SphereBody& body,
                        const Vec3& feet) {
    // Down from floor_rise over the feet: a hit is a floor at or over them,
    // e.g. MAP.280 set 46, 6 units under a ramp.
    const Vec3 top = feet + Vec3{0.0f, floor_rise, 0.0f};
    const std::optional<Vec3> floor = floor_under(world, top, floor_rise);
    if (!floor) {
        return feet;
    }

    // Out of the slope it grazes there (set 46: a steep ramp beside the
    // marker); where he still does not fit, clear() decides.
    const Vec3 above{0.0f, 1.0f, 0.0f};
    const Vec3 raised = *floor + world.depenetrate(
                                     body, *floor + above,
                                     player::PlayerController::skin);
    if (world.overlaps(body, raised + above)) {
        return feet;
    }
    return raised;
}

Vec3 PlayerStart::ground(CollisionWorld& world, const SphereBody& body,
                         const Vec3& feet) {
    // DOS finds the floor under the marker (FUN_00138d00, terrain included)
    // and stands the feet on it. The body is swept down from the feet, free
    // after clear(), as the walk's floor snap does.
    Hit floor;
    if (!world.ground_probe(body, feet, ground_reach, floor)) {
        return feet;
    }

    const float drop = std::max(floor.time - player::PlayerController::skin,
                                0.0f);
    return feet - Vec3{0.0f, drop, 0.0f};
}

}  // namespace skynet
