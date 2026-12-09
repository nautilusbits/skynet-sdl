#pragma once

// The HUMAN's MOTION DETECTOR (weapon record 13; SKYNET.EXE v1.01
// FUN_0011ff00): a top-down plot on the scanner's own screen. What it plots of
// a network game's players is net::MotionDetector::scan().

#include <cmath>
#include <optional>
#include <string>
#include <vector>

#include "retroeng/core/math.h"
#include "retroeng/render/rectangle.h"

namespace skynet::weapons {

using retroeng::Vec2;
using retroeng::Vec3;
using retroeng::render::Rect;

/// A pixel of WEAPON13.CFA's low frame (System.Drawing.Point).
struct ScannerPoint {
    int x = 0;
    int y = 0;

    friend bool operator==(const ScannerPoint& a, const ScannerPoint& b) {
        return a.x == b.x && a.y == b.y;
    }
    friend bool operator!=(const ScannerPoint& a, const ScannerPoint& b) {
        return !(a == b);
    }
};

/// A dot on the scanner's screen, in WEAPON13.CFA's low-frame pixels; the
/// target is redrawn in 0x0c.
struct ScannerBlip {
    ScannerPoint at;
    bool target = false;
};

/// The scanner's dots and the target's name (null: nobody ahead).
struct ScannerPlot {
    std::vector<ScannerBlip> blips;
    std::optional<std::string> target;
};

class Scanner {
public:
    /// The scanner's screen in WEAPON13.CFA's low frame (table 0x38504:
    /// x 39 -20..+21, y 32 -20..+2), the clip of the plot:
    /// Rectangle.FromLTRB(19, 12, 60, 34).
    static const Rect screen;

    /// The holder's point on the screen, and the top-centre of the target's
    /// name.
    static constexpr ScannerPoint holder{39, 32};
    static constexpr ScannerPoint name_at{39, 38};

    /// World units a pixel of the plot (FUN_00120265: (v + 0x40) >> 7).
    static constexpr float units_per_pixel = 128.0f;

    /// The distance ahead is scaled by 180 / 200 (0xe666, [0x5f158]) before
    /// the pixels.
    static constexpr float ahead_scale = 0.9f;

    /// Palette indices of a blip (0xb3) and of the target and its name (0x0c).
    static constexpr int blip_index = 0xb3;
    static constexpr int target_index = 0x0c;

    /// WEAPON13.CFA's frames (both sets) and record 13's animation rate
    /// (+0x2c).
    static constexpr int sweep_frames = 7;
    static constexpr float sweep_fps = 18.0f;
    static constexpr float sweep_seconds = sweep_frames / sweep_fps;

    /// MOTLOOP2.RAW (0x61), played as the sweep starts over (0x11ffff).
    static constexpr int sweep_sound = 0x61;

    /// The single-player branch of FUN_0011ff00 ([0x30a50] bit 0x40000
    /// clear): a 0xb3 blip for each actor DOS's sweep lists (`robots`, the
    /// 0x4c808 list of 0x12984d), rotated as the avatars' scan does and
    /// clipped to screen; no target and no name (that search runs in a
    /// network game only).
    static ScannerPlot scan(const std::vector<Vec3>& robots, const Vec3& eye,
                            float yaw);

    /// World units to plot pixels, rounded as DOS shifts:
    /// (v + 0x40) >> 7.
    static int pixels(float units);

    /// FUN_00120265: a position's offset in the holder's frame (the player's
    /// yaw: ahead -sin, -cos), ahead scaled, then pixels up the screen from
    /// holder.
    struct Plotted {
        ScannerPoint at;
        float side = 0.0f;
        float forward = 0.0f;
    };
    static Plotted plot(const Vec3& position, const Vec3& eye, float yaw);
};

/// The scanner's sweep clock (FUN_0011ff00's [0x44446]): from the draw it is
/// taken into the hand it counts WEAPON13.CFA's frames at 18 a second, and
/// each time it stands on frame 0 DOS plays MOTLOOP2.RAW (restarting it);
/// here, once a cycle.
class ScannerSweep {
public:
    /// Advances `seconds`; true when the sweep starts (over): time to beep.
    bool tick(float seconds);

    /// The scanner left the hand: the next one starts a sweep.
    void reset() { t_ = -1.0f; }

private:
    static long long cycle(float t) {
        return static_cast<long long>(
            std::floor(t / Scanner::sweep_seconds));
    }

    float t_ = -1.0f;
};

}  // namespace skynet::weapons
