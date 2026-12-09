#include "gameplay/campaign/radiation.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <utility>

#include "formats/map_file.h"

namespace skynet::campaign {

namespace {

// A source's dose per unit inside its strength, and its cap (in 1/256).
constexpr int per_unit = 50;
constexpr int source_cap = 0x3200;
// (sum + 0x80) >> 8: the dose rounded from 1/256.
constexpr int dose_round = 0x80;
constexpr int dose_shift = 8;

// 0x14d794: the largest axis plus a quarter of the other two.
int rough(const retroeng::Vec3& d) {
    const int x = std::abs(static_cast<int>(d.x));
    const int y = std::abs(static_cast<int>(d.y));
    const int z = std::abs(static_cast<int>(d.z));
    const int max = std::max(x, std::max(y, z));
    return max + (x >> 2) + (y >> 2) + (z >> 2) - (max >> 2);
}

}  // namespace

std::optional<Radiation> Radiation::find(const formats::MapFile& map) {
    std::vector<Source> sources;
    const formats::MapEntity* floor = nullptr;
    for (const formats::MapEntity& e : map.entities()) {
        if (e.variant() != formats::MapEntityVariant::Sprite || !e.is_marker()) {
            continue;
        }

        if (e.marker_type == source_marker && e.param16 > 0) {
            sources.push_back(Source{
                retroeng::Vec3{static_cast<float>(e.x), static_cast<float>(e.y),
                               static_cast<float>(e.z)},
                e.param16});
        }
        if (e.marker_type == floor_marker && floor == nullptr) {
            floor = &e;
        }
    }

    const int floor_dose = floor != nullptr ? floor->param16 : 0;
    if (sources.empty() && floor_dose == 0) {
        return std::nullopt;
    }

    const float floor_y = floor != nullptr ? static_cast<float>(floor->y) : 0.0f;
    return Radiation(std::move(sources), floor_y, floor_dose);
}

int Radiation::dose(const retroeng::Vec3& eye, float eye_height) const {
    const retroeng::Vec3 p{eye.x, -eye.y + eye_height / 2.0f, -eye.z};
    int sum = 0;
    for (const Source& source : sources_) {
        const retroeng::Vec3 d = source.at - p;
        if ((rough(d) * 3 >> 2) > source.strength) {
            continue;
        }

        const int r = source.strength - static_cast<int>(d.length());
        if (r <= 0) {
            continue;
        }

        sum += std::min(r * per_unit, source_cap);
    }

    int dose = (sum + dose_round) >> dose_shift;
    if (floor_dose_ != 0 && p.y <= floor_y_) {
        dose += floor_dose_;
    }
    return dose;
}

float Radiation::points(int dose, float seconds) {
    if (dose <= 0) {
        return 0.0f;
    }
    // MathF.Round: halves to even, as the default rounding mode.
    return std::max(1.0f, std::nearbyint(static_cast<float>(dose) * seconds));
}

}  // namespace skynet::campaign
