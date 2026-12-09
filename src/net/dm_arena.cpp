// Port of SkyNet.Game/Net/DmArena.cs.

#include "net/dm_arena.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <utility>
#include <vector>

#include "gameplay/player/player_start.h"

namespace skynet::net {

namespace {

using formats::MapEntity;
using formats::MapEntityVariant;
using formats::WldTerrain;

/// A spawn marker's feet: the map's floor level plus 0x10.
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

/// An item spot: the marker's place; on the terrain outdoors.
Vec3 ground(const MapEntity& entity, const WldTerrain* wld) {
    Vec3 p{static_cast<float>(entity.x), -static_cast<float>(entity.y),
           -static_cast<float>(entity.z)};
    if (wld != nullptr) {
        p.y = static_cast<float>(wld->height_at(p.x, -p.z));
    }
    return p;
}

/// Where a vehicle parks: the marker's place, at least on the terrain
/// outdoors.
Vec3 parking(const MapEntity& entity, const WldTerrain* wld) {
    Vec3 p{static_cast<float>(entity.x), -static_cast<float>(entity.y),
           -static_cast<float>(entity.z)};
    if (wld != nullptr) {
        p.y = std::max(p.y, static_cast<float>(wld->height_at(p.x, -p.z)));
    }
    return p;
}

}  // namespace

std::optional<DmArena> DmArena::load(const formats::GameData& data,
                                     int map_number) {
    const std::optional<formats::MapFile> map = data.load_map(map_number);
    if (!map) {
        return std::nullopt;
    }

    std::optional<std::pair<WldTerrain, std::string>> wld;
    if (map->is_outdoor()) {
        wld = data.load_wld_for(map_number);
    }
    return from(*map, wld ? &wld->first : nullptr, map_number);
}

DmArena DmArena::from(const formats::MapFile& map, const WldTerrain* wld,
                      int map_number) {
    std::map<int, std::vector<const MapEntity*>> by_type;
    for (const MapEntity& entity : map.entities()) {
        if (entity.variant() == MapEntityVariant::Sprite &&
            entity.is_marker() && entity.marker_type >= 0) {
            by_type[entity.marker_type].push_back(&entity);
        }
    }

    DmArena arena;
    arena.map = map_number;

    for (const int set : spawn_sets) {
        const auto found = by_type.find(set);
        if (found == by_type.end()) {
            continue;
        }

        std::vector<Vec3> facing;
        if (const auto next = by_type.find(set + 1); next != by_type.end()) {
            facing.reserve(next->second.size());
            for (const MapEntity* marker : next->second) {
                facing.push_back(marker_feet(*marker));
            }
        }

        for (const MapEntity* marker : found->second) {
            Vec3 p = marker_feet(*marker);
            const float yaw = facing_yaw(facing, p);
            if (wld != nullptr) {
                const float floor =
                    static_cast<float>(wld->height_at(p.x, -p.z));
                if (p.y < floor + PlayerStart::ground_lift) {
                    p.y = floor + PlayerStart::ground_lift;
                }
            }
            arena.spawns.push_back(DmSpawn{p, yaw});
        }
    }

    const auto spots = [&](int type, bool lift) {
        std::vector<Vec3> list;
        const auto found = by_type.find(type);
        if (found == by_type.end()) {
            return list;
        }
        list.reserve(found->second.size());
        for (const MapEntity* marker : found->second) {
            list.push_back(lift ? parking(*marker, wld) : ground(*marker, wld));
        }
        return list;
    };

    arena.item_spots = spots(item_marker, false);
    arena.jeep_spots = spots(jeep_marker, true);
    arena.hk_spots = spots(hk_marker, true);
    return arena;
}

}  // namespace skynet::net
