// Port of SkyNet.Game/IndoorShading.cs.

#include "world/lights/indoor_shading.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>

namespace skynet {

using formats::HazeTable;
using formats::Palette;
using retroeng::Vec3;

IndoorShading::IndoorShading(const formats::MapFile& map,
                             const HazeTable& haze, const Palette& palette)
    : row_brightness_(static_cast<std::size_t>(HazeTable::steps)) {
    const auto lum = [&palette](int index) {
        return 0.299f * static_cast<float>(palette.r(index)) +
               0.587f * static_cast<float>(palette.g(index)) +
               0.114f * static_cast<float>(palette.b(index));
    };

    float full = 0.0f;
    for (int i = 1; i < 256; ++i) {
        full += lum(i);
    }
    for (int s = 0; s < HazeTable::steps; ++s) {
        float sum = 0.0f;
        for (int i = 1; i < 256; ++i) {
            sum += lum(haze.map(s, i));
        }
        row_brightness_[static_cast<std::size_t>(s)] =
            full > 0.0f ? sum / full
                        : static_cast<float>(s) /
                              static_cast<float>(HazeTable::steps - 1);
    }

    ambient_level_ = level_of(ambient());
    for (const formats::MapEntity& e : map.entities()) {
        if (e.variant() == formats::MapEntityVariant::Light &&
            e.light_enable > 0) {
            const float enable = std::fabs(static_cast<float>(e.light_enable));
            lights_.push_back(Light{
                Vec3{static_cast<float>(e.x), -static_cast<float>(e.y),
                     -static_cast<float>(e.z)},
                std::clamp(enable * light_range_per_unit, range_min, range_max),
                std::clamp(static_cast<float>(e.light_intensity) /
                               light_energy_div,
                           energy_min, energy_max)});
        }
    }
}

std::uint8_t IndoorShading::vertex_shade(const Vec3& position,
                                         const Vec3& normal) const {
    float light = ambient();
    for (const Light& source : lights_) {
        const float d = retroeng::distance(source.position, position);
        if (d >= source.range || d < 1e-3f) {
            continue;
        }

        float nd = d / source.range;
        nd *= nd;
        nd *= nd;
        const float window = (1.0f - nd) * (1.0f - nd);
        const float ndotl =
            normal == Vec3::zero()
                ? 1.0f
                : std::fabs(retroeng::dot(normal,
                                          (source.position - position) / d));
        light += source.energy * ndotl * window / d;
    }

    return static_cast<std::uint8_t>(level_of(light));
}

int IndoorShading::level_of(float brightness) const {
    int best = HazeTable::steps - 1;
    float best_error = std::numeric_limits<float>::max();
    for (std::size_t s = 0; s < row_brightness_.size(); ++s) {
        const float error = std::fabs(row_brightness_[s] - brightness);
        if (error < best_error) {
            best = static_cast<int>(s);
            best_error = error;
        }
    }
    return best;
}

}  // namespace skynet
