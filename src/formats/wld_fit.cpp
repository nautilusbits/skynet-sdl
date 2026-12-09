#include "formats/wld_fit.h"

#include <cmath>

namespace skynet::formats {

std::vector<GroundPoint> WldFit::ground_points(const MapFile& map) {
    std::vector<GroundPoint> points;
    for (const MapEntity& entity : map.entities()) {
        if ((entity.flags & 3) == 3 && entity.marker_type >= 0) {
            points.push_back(GroundPoint{static_cast<double>(entity.x),
                                         -(static_cast<double>(entity.y + 0x10)),
                                         static_cast<double>(entity.z)});
        }
    }
    if (static_cast<int>(points.size()) < min_points) {
        for (const MapEntity& entity : map.entities()) {
            if ((entity.flags & 3) == 1) {
                points.push_back(GroundPoint{static_cast<double>(entity.x),
                                             -static_cast<double>(entity.y),
                                             static_cast<double>(entity.z)});
            }
        }
    }
    return points;
}

int WldFit::score(const WldTerrain& wld,
                  const std::vector<GroundPoint>& points) {
    int on = 0;
    for (const GroundPoint& point : points) {
        if (std::abs(point.up - wld.height_at(point.x, point.z)) <= step) {
            ++on;
        }
    }
    return on;
}

std::optional<WldFitResult> WldFit::best_fit(
    const MapFile& map, const std::vector<WldCandidate>& candidates) {
    const std::vector<GroundPoint> points = ground_points(map);
    if (static_cast<int>(points.size()) < min_points) {
        return std::nullopt;
    }

    std::string best;
    int best_on = 0;
    for (const WldCandidate& candidate : candidates) {
        if (candidate.wld == nullptr) {
            continue;
        }
        const int on = score(*candidate.wld, points);
        if (on > best_on) {
            best_on = on;
            best = candidate.suffix;
        }
    }

    if (static_cast<double>(best_on) <
        static_cast<double>(points.size()) * min_share) {
        return std::nullopt;
    }
    return WldFitResult{best, best_on, static_cast<int>(points.size())};
}

}  // namespace skynet::formats
