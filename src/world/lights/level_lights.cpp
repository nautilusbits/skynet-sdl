#include "world/lights/level_lights.h"

#include <algorithm>

#include "retroeng/render/lights.h"
#include "retroeng/render/srgb.h"
#include "formats/game_data.h"
#include "formats/map_file.h"
#include "world/behaviour/level_behaviour.h"
#include "world/lights/emissive_lamps.h"
#include "world/lights/mast_lamps.h"

namespace skynet::lights {

using retroeng::render::light_falloff::energy_at_ref;
using retroeng::render::light_falloff::map_light_energy;
using retroeng::render::light_falloff::map_light_range;

bool BehaviourLights::tracks(int offset) const {
    return behaviour_->has_light(offset);
}

bool BehaviourLights::on(int offset) const {
    return behaviour_->light_on(offset);
}

int BehaviourLights::intensity(int offset) const {
    return behaviour_->light_intensity(offset);
}

Vec3 LevelLights::outdoor_lamp_srgb() {
    return Vec3{1.0f, 0.86f, 0.62f};
}

LevelLights::LevelLights(std::vector<MapLight> map)
    : map_(std::move(map)), map_lights_(map_.size()) {}

LevelLights::LevelLights(std::vector<MapLight> map,
                         std::vector<LampLight> lamps, int map_number,
                         const std::vector<LampOverride>* overrides)
    : map_(EmissiveLamps::at_bulbs(map, lamps)), lamps_(std::move(lamps)) {
    // A mod's hand lights join the baked lamps (the shipped ones are baked in).
    const std::vector<LampLight> hand =
        EmissiveLamps::hand(LampSpots::current_lights(), map_number);
    lamps_.insert(lamps_.end(), hand.begin(), hand.end());

    const std::vector<LampOverride>& rows =
        overrides != nullptr ? *overrides : LampSpots::current();
    lamp_lights_.reserve(lamps_.size());
    for (const LampLight& lamp : lamps_) {
        retroeng::render::PointLight light =
            LampSpots::derive(lamp, linear(lamp.colour));
        // A fire's row selects by entity and texture, not by a model.
        const std::optional<std::string> model =
            lamp.flicker ? std::nullopt
                         : std::optional<std::string>(lamp.model);
        for (const LampOverride& row :
             LampSpots::rows_for(rows, map_number, lamp.entity, model,
                                 lamp.texture)) {
            light = LampSpots::apply(light, row, lamp.facing);
        }
        lamp_lights_.push_back(light);
    }

    map_lights_.resize(map_.size());
    for (std::size_t i = 0; i < map_.size(); ++i) {
        const MapLight& m = map_[i];
        std::optional<retroeng::render::PointLight> light;
        for (const LampOverride& row :
             LampSpots::rows_for(rows, map_number, m.offset, std::nullopt,
                                 -1)) {
            const retroeng::render::PointLight base =
                light.value_or(retroeng::render::PointLight(
                    m.position, m.colour, m.range, m.energy));
            light = LampSpots::apply(base, row);
        }
        map_lights_[i] = light;
    }

    spot_count_ = 0;
    for (const retroeng::render::PointLight& light : lamp_lights_) {
        spot_count_ += light.is_spot() ? 1 : 0;
    }
    for (const std::optional<retroeng::render::PointLight>& light :
         map_lights_) {
        spot_count_ += light && light->is_spot() ? 1 : 0;
    }
}

std::vector<MapLight> LevelLights::map_lights_of(
    const formats::MapFile& map) {
    std::vector<MapLight> lights;
    const Vec3 outdoor_colour = linear(outdoor_lamp_srgb());
    for (const formats::MapEntity& entity : map.entities()) {
        if (entity.variant() != formats::MapEntityVariant::Light) {
            continue;
        }

        const float dos = map_light_energy(entity.light_intensity);
        const float intensity =
            map.is_outdoor()
                ? std::clamp(dos * outdoor_lamp_scale, outdoor_lamp_min,
                             outdoor_lamp_max)
                : std::min(dos, map_light_max_enhanced);

        MapLight light;
        light.offset = entity.file_offset;
        light.position = Vec3{static_cast<float>(entity.x),
                              -static_cast<float>(entity.y),
                              -static_cast<float>(entity.z)};
        light.colour = map.is_outdoor() ? outdoor_colour : Vec3::one();
        light.range = map_light_range(entity.light_enable);
        light.energy = energy_at_ref(intensity);
        light.intensity_word = entity.light_intensity;
        light.starts_on = entity.light_enable > 0;
        lights.push_back(std::move(light));
    }
    return lights;
}

std::vector<MapLight> LevelLights::map_lights_of(
    const formats::MapFile& map, const formats::GameData* data, int number) {
    std::vector<MapLight> lights = map_lights_of(map);
    return data != nullptr && map.is_outdoor()
               ? MastLamps::apply(
                     std::move(lights),
                     MastLamps::posts_of(*data, map, number))
               : lights;
}

float LevelLights::energy_now(const MapLight& light,
                              const LightStates* states) {
    if (states == nullptr || !states->tracks(light.offset)) {
        return light.starts_on ? light.energy : 0.0f;
    }

    if (!states->on(light.offset)) {
        return 0.0f;
    }

    // A fade below zero (0x11, 0x12) is dark, not the light's full energy.
    const int word = states->intensity(light.offset);
    if (word < 0) {
        return 0.0f;
    }
    return light.intensity_word > 0
               ? light.energy * static_cast<float>(word) /
                     static_cast<float>(light.intensity_word)
               : light.energy;
}

void LevelLights::append(std::vector<retroeng::render::PointLight>& into,
                         float seconds, const LightStates* states) const {
    for (std::size_t i = 0; i < map_.size(); ++i) {
        const MapLight& light = map_[i];
        const float energy = energy_now(light, states);
        if (energy > 0.0f && !map_lights_[i] && !light.heads.empty()) {
            for (const retroeng::render::PointLight& head : light.heads) {
                retroeng::render::PointLight scaled = head;
                if (light.energy > 0.0f) {
                    scaled.energy = head.energy * energy / light.energy;
                }
                into.push_back(scaled);
            }
        } else if (energy > 0.0f) {
            if (map_lights_[i]) {
                retroeng::render::PointLight scaled = *map_lights_[i];
                if (light.energy > 0.0f) {
                    scaled.energy = scaled.energy * energy / light.energy;
                }
                into.push_back(scaled);
            } else {
                into.push_back(retroeng::render::PointLight(
                    light.position, light.colour, light.range, energy));
            }
        }
    }

    // The art lamps (steady) and the fires flickering at `seconds`.
    for (std::size_t i = 0; i < lamps_.size(); ++i) {
        retroeng::render::PointLight light = lamp_lights_[i];
        if (lamps_[i].flicker) {
            light.energy =
                light.energy *
                EmissiveLamps::flicker_scale(seconds, lamps_[i].phase);
        }
        into.push_back(light);
    }
}

void LevelLights::append_steady(
    std::vector<retroeng::render::PointLight>& into) const {
    append(into, 0.0f, nullptr);

    // The lamps come last, in order: the fires' flicker at t = 0 replaced by
    // its mean.
    const std::size_t first = into.size() - lamps_.size();
    for (std::size_t i = 0; i < lamps_.size(); ++i) {
        if (!lamps_[i].flicker) {
            continue;
        }
        into[first + i] = lamp_lights_[i];
        into[first + i].energy =
            lamp_lights_[i].energy * EmissiveLamps::mean_flicker;
    }
}

Vec3 LevelLights::linear(const Vec3& srgb) {
    return Vec3{retroeng::render::srgb::to_linear(srgb.x),
                retroeng::render::srgb::to_linear(srgb.y),
                retroeng::render::srgb::to_linear(srgb.z)};
}

}  // namespace skynet::lights
