// Port of SkyNet.Game/Automap/AutomapLight.cs.

#include "ui/automap/automap_light.h"

#include <algorithm>
#include <cmath>

#include "formats/palette.h"
#include "render/level.h"

namespace skynet::automap {

const Vec3& AutomapLight::towards_light() {
    static const Vec3 towards =
        Vec3{static_cast<float>(0x400), static_cast<float>(0x2000),
             static_cast<float>(0x1000)}
            .normalized();
    return towards;
}

int AutomapLight::ambient_row() { return row_of(ambient); }

std::uint8_t AutomapLight::shade(const Vec3& normal) {
    const float facing =
        normal.length_squared() == 0.0f
            ? 1.0f
            : std::max(0.0f, retroeng::dot(normal.normalized(),
                                           towards_light()));
    return static_cast<std::uint8_t>(row_of(ambient + intensity * facing));
}

AutomapStyle AutomapLight::style_of(Detail detail) {
    return detail == Detail::High ? AutomapStyle::Textured
                                  : AutomapStyle::Flat;
}

int AutomapLight::row_of(float brightness) {
    return static_cast<int>(std::lround(std::clamp(brightness, 0.0f, 1.0f) *
                                        static_cast<float>(
                                            formats::HazeTable::steps - 1)));
}

retroeng::render::Material AutomapLight::unlit(
    retroeng::render::Material material) {
    material.shading = retroeng::render::Shading::Original;
    material.unfogged = true;
    return material;
}

}  // namespace skynet::automap
