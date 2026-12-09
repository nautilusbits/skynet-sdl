#include "gameplay/weapons/scanner.h"

#include <cmath>

namespace skynet::weapons {

const Rect Scanner::screen{19, 12, 60 - 19, 34 - 12};

ScannerPlot Scanner::scan(const std::vector<Vec3>& robots,
                                 const Vec3& eye, float yaw) {
    ScannerPlot plot;
    for (const Vec3& r : robots) {
        const ScannerPoint at = Scanner::plot(r, eye, yaw).at;
        if (screen.contains(at.x, at.y)) {
            plot.blips.push_back(ScannerBlip{at, false});
        }
    }
    return plot;
}

Scanner::Plotted Scanner::plot(const Vec3& position,
                                             const Vec3& eye, float yaw) {
    const Vec2 right{std::cos(yaw), -std::sin(yaw)};
    const Vec2 ahead{-std::sin(yaw), -std::cos(yaw)};
    const Vec2 d{position.x - eye.x, position.z - eye.z};
    const float side = d.x * right.x + d.y * right.y;
    const float forward = (d.x * ahead.x + d.y * ahead.y) * ahead_scale;
    return Plotted{ScannerPoint{holder.x + pixels(side),
                                holder.y + pixels(-forward)},
                   side, forward};
}

int Scanner::pixels(float units) {
    return static_cast<int>(
        std::floor((units + units_per_pixel / 2.0f) / units_per_pixel));
}

bool ScannerSweep::tick(float seconds) {
    if (t_ < 0.0f) {
        t_ = 0.0f;
        return true;
    }

    const long long before = cycle(t_);
    t_ += seconds;
    return cycle(t_) > before;
}

}  // namespace skynet::weapons
