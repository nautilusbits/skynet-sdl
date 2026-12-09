#pragma once

// Port of SkyNet.Game/IndoorShading.cs: the interior light model of the Godot
// port (main.gd _light_level): an ambient of Level.IndoorAmbient plus every
// variant-2 light that starts on, as Godot lights a vertex:
// energy * |N.L| * (1 - (d / range)^4)^2 / d. The brightness becomes the
// HAZE.000 row whose mean brightness over the palette is nearest, so it stays
// palette-exact. Pure CPU: the level reads it at run time, the map baker shades
// the vertices with it.

#include <cstdint>
#include <vector>

#include "retroeng/core/math.h"
#include "formats/map_file.h"
#include "formats/palette.h"

namespace skynet {

class IndoorShading {
public:
    /// The Godot port's interior ambient (main.gd INDOOR_AMBIENT; Level's).
    static constexpr retroeng::Vec3 indoor_ambient{0.62f, 0.62f, 0.68f};

    /// A light's range per unit of its enable field, and its energy divisor,
    /// with their clamps (main.gd LIGHT_RANGE_PER_UNIT, LIGHT_ENERGY_DIV).
    static constexpr float light_range_per_unit = 10.0f;
    static constexpr float light_energy_div = 14.0f;
    static constexpr float range_min = 400.0f;
    static constexpr float range_max = 6000.0f;
    static constexpr float energy_min = 0.4f;
    static constexpr float energy_max = 3.5f;

    IndoorShading(const formats::MapFile& map, const formats::HazeTable& haze,
                  const formats::Palette& palette);

    /// The shade level (HAZE.000 row) of the ambient alone.
    int ambient_level() const { return ambient_level_; }

    int light_count() const { return static_cast<int>(lights_.size()); }

    /// The shade level at a point with a normal (zero normal: as if facing
    /// every light).
    std::uint8_t vertex_shade(const retroeng::Vec3& position,
                              const retroeng::Vec3& normal) const;

    /// The ambient's brightness.
    static constexpr float ambient() {
        return (indoor_ambient.x + indoor_ambient.y + indoor_ambient.z) / 3.0f;
    }

private:
    struct Light {
        retroeng::Vec3 position;
        float range = 0.0f;
        float energy = 0.0f;
    };

    /// The HAZE.000 row nearest to a brightness (1: the palette as drawn).
    int level_of(float brightness) const;

    std::vector<float> row_brightness_;
    std::vector<Light> lights_;
    int ambient_level_ = formats::HazeTable::steps - 1;
};

}  // namespace skynet
