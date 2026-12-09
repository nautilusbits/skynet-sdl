#pragma once

// Port of SkyNet.Formats/WldFit.cs: the substitute heightmap for an outdoor
// map that ships without its own WLD (Future Shock's MAP.040 and MAP.080).

#include <optional>
#include <string>
#include <vector>

#include "formats/map_file.h"
#include "formats/wld_terrain.h"

namespace skynet::formats {

/// A ground point from a map, as (x, height up, DOS z).
struct GroundPoint {
    double x = 0.0;
    double up = 0.0;
    double z = 0.0;
};

/// A heightmap chosen for a map: its file suffix ("030") and how many ground
/// points it carries.
struct WldFitResult {
    std::string suffix;
    int on_ground = 0;
    int points = 0;

    bool operator==(const WldFitResult& other) const {
        return suffix == other.suffix && on_ground == other.on_ground &&
               points == other.points;
    }
};

struct WldCandidate {
    std::string suffix;
    const WldTerrain* wld = nullptr;
};

class WldFit {
public:
    static constexpr double step = 60.0;
    static constexpr double min_share = 0.33;
    static constexpr int min_points = 8;

    /// The points scored, as (x, height up, DOS z): every marker (variant 3
    /// with a marker type) at -(y + 16), the marker's foot; with fewer than 8
    /// markers, the map's meshes at -y are added.
    static std::vector<GroundPoint> ground_points(const MapFile& map);

    /// How many of `points` lie within `step` of the drawn ground.
    static int score(const WldTerrain& wld,
                     const std::vector<GroundPoint>& points);

    /// The best of `candidates`, taken in the order given (the first wins a
    /// tie); nullopt when the map has fewer than 8 points or nothing reaches
    /// the share.
    static std::optional<WldFitResult> best_fit(
        const MapFile& map, const std::vector<WldCandidate>& candidates);
};

}  // namespace skynet::formats
