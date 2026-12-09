#include "world/water/water_level.h"

#include <cmath>

#include "formats/map_file.h"

namespace skynet::water {

std::optional<WaterLevel> WaterLevel::find(const formats::MapFile& map) {
    const int markers[2] = {marker_clear, marker_murky};
    for (int marker : markers) {
        for (const formats::MapEntity& entity : map.entities()) {
            if (entity.variant() == formats::MapEntityVariant::Sprite &&
                entity.is_marker() && entity.marker_type == marker) {
                return WaterLevel{
                    marker, -static_cast<float>(entity.y - marker_lift)};
            }
        }
    }

    return std::nullopt;
}

void WaterLevel::tick(float dt) {
    const float gap = target_ - surface_;
    const float step = glide() * dt;
    surface_ = std::fabs(gap) <= step
                   ? target_
                   : surface_ + std::copysign(step, gap);
}

}  // namespace skynet::water
