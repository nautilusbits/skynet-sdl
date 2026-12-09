#pragma once

// Port of SkyNet.Game/Enhanced/MastLamps.cs: floodlights for the enhanced
// look's lamp posts. An outdoor street lamp is a tall billboard (MAP.210's
// base: 204/22, a post ~400 u high with two floodlight heads) with a variant-2
// map light placed at its foot, ~25 u over the ground; the heads' lenses
// aren't lit in the art, so no art lamp marks them. Lit where the map puts it,
// the light (omni, 0.15-0.9 at 150 u) only made a smudge round the foot. A map
// light standing at a tall sprite is lifted to the sprite's head and lit as a
// spot down, a pool round the post on the ground and the walls near it:
//
//   outdoor map light <= reach u across from a sprite >= min_height u high
//     -> at the sprite's foot + height * head_height, spot straight down (a
//        billboard turns its heads to the viewer, so the pool is round), cone
//        inner..outer degrees, intensity_at_ref at 150 u, range height *
//        range_per_height (at least the map's)
//
// It keeps the map light's colour; the behaviour still switches and dims it
// through the map light (LevelLights::append), and a lights/lamps.json row for
// the light replaces it.

#include <optional>
#include <vector>

#include "retroeng/core/math.h"
#include "retroeng/render/point_light.h"

#include "world/lights/level_lights.h"

namespace skynet::formats {
class GameData;
class MapFile;
}  // namespace skynet::formats

namespace skynet::lights {

using retroeng::Vec3;

class MastLamps {
public:
    static constexpr float min_height = 250.0f;
    static constexpr float reach = 96.0f;
    static constexpr float head_height = 0.92f;
    static constexpr float inner = 30.0f;
    static constexpr float outer = 62.0f;
    static constexpr float intensity_at_ref = 12.0f;
    static constexpr float range_per_height = 6.0f;
    static constexpr float range_max = 3200.0f;

    /// A sprite standing in the world: its foot, its world height and its
    /// index (bank << 7 | record).
    struct Post {
        Vec3 foot;
        float height = 0.0f;
        int sprite_index = 0;
    };

    /// A map's non-marker sprites at least min_height high, placed as Level
    /// places its billboards outdoors (the foot on the ground).
    static std::vector<Post> posts_of(const formats::GameData& data,
                                      const formats::MapFile& map, int number);

    /// The map lights with their posts' floodlights (MapLight::heads) set.
    static std::vector<MapLight> apply(std::vector<MapLight> lights,
                                       const std::vector<Post>& posts);

    /// A map light's floodlight when it stands at a post (above), else null.
    static std::optional<retroeng::render::PointLight> heads(
        const MapLight& light, const std::vector<Post>& posts);
};

}  // namespace skynet::lights
