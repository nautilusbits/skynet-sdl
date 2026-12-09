#include "world/lights/mast_lamps.h"

#include <algorithm>
#include <limits>
#include <map>

#include "retroeng/render/lights.h"
#include "formats/game_data.h"
#include "formats/map_file.h"
#include "formats/texture_bank.h"
#include "formats/wld_terrain.h"
#include "world/lights/emissive_lamps.h"

namespace skynet::lights {

using retroeng::render::light_falloff::energy_at_ref;
using retroeng::render::PointLight;
using formats::GameData;
using formats::MapEntity;
using formats::MapEntityVariant;
using formats::MapFile;
using formats::TextureBank;
using formats::WldTerrain;

std::vector<MastLamps::Post> MastLamps::posts_of(const GameData& data,
                                                 const MapFile& map,
                                                 int number) {
    std::vector<Post> posts;
    if (!map.is_outdoor()) {
        return posts;
    }

    std::map<int, std::optional<TextureBank>> banks;
    const auto bank = [&](int n) -> const TextureBank* {
        auto it = banks.find(n);
        if (it == banks.end()) {
            it = banks.emplace(n, data.load_texture_bank(n)).first;
        }
        return it->second ? &*it->second : nullptr;
    };

    std::map<int, std::optional<float>> heights;
    std::optional<WldTerrain> wld;
    bool wld_loaded = false;
    for (const MapEntity& e : map.entities()) {
        if (e.variant() != MapEntityVariant::Sprite || e.is_marker() ||
            e.marker_type != -1 || e.sprite_index < 0) {
            continue;
        }

        auto it = heights.find(e.sprite_index);
        if (it == heights.end()) {
            it = heights
                     .emplace(e.sprite_index,
                              EmissiveLamps::sprite_height(
                                  data, e.sprite_bank(), e.sprite_record(),
                                  bank))
                     .first;
        }
        if (!it->second || *it->second < min_height) {
            continue;
        }

        if (!wld_loaded) {
            if (auto found = data.load_wld_for(number)) {
                wld = std::move(found->first);
            }
            wld_loaded = true;
        }

        const float foot_y =
            wld ? static_cast<float>(wld->height_at(e.x, e.z))
                : -static_cast<float>(e.y);
        posts.push_back(Post{Vec3{static_cast<float>(e.x), foot_y,
                                  -static_cast<float>(e.z)},
                             *it->second, e.sprite_index});
    }
    return posts;
}

std::vector<MapLight> MastLamps::apply(std::vector<MapLight> lights,
                                       const std::vector<Post>& posts) {
    for (MapLight& light : lights) {
        if (std::optional<PointLight> heads_of = heads(light, posts)) {
            light.heads.clear();
            light.heads.push_back(*heads_of);
        }
    }
    return lights;
}

std::optional<PointLight> MastLamps::heads(
    const MapLight& light, const std::vector<Post>& posts) {
    const Vec3 p = light.position;
    const Post* found = nullptr;
    float best = std::numeric_limits<float>::max();
    for (const Post& post : posts) {
        const float across =
            retroeng::Vec2{post.foot.x - p.x, post.foot.z - p.z}.length();
        if (across <= reach && across < best &&
            p.y < post.foot.y + post.height * head_height) {
            found = &post;
            best = across;
        }
    }

    if (found == nullptr) {
        return std::nullopt;
    }

    const Vec3 head{found->foot.x, found->foot.y + found->height * head_height,
                    found->foot.z};
    const float range =
        std::max(light.range,
                 std::min(found->height * range_per_height, range_max));
    return PointLight(head, light.colour, range,
                      energy_at_ref(intensity_at_ref))
        .as_spot(-Vec3::unit_y(), inner, outer);
}

}  // namespace skynet::lights
