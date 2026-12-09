#pragma once

// Port of SkyNet.Game/Net/MotionDetector.cs: the marks over the 3D view, after
// SKYNET.EXE v1.01 FUN_00132b00. In DOS that is the TERMINATOR's machine
// vision: it runs only in a network game and only while [0x30a54] bit 4 is
// set, which 0x134a39 sets every frame for a machine avatar (7 or 13) that is
// alive and not under water. It walks the actor list, takes the 3D distance
// (FUN_0014d775) from the eye to each player present and marks the ones
// 50..2500 units away (near..far) whose projected point falls inside the
// viewport, with no line-of-sight test (through walls), in colour 0xb8:
//  - a dot at the point (FUN_00011da0, glyph 0x12), flashing (0xb4, the same
//    green lit) while it sits under the crosshair, DOS x 0x8d..0xb3 of 320;
//  - the name (Trg_String "#P") at (x+4, y-6) and the range, units / 0x28 then
//    "M", at (x+4, y+2), in 320 x 200 pixels;
//  - a dead body (its flag 4) gets Ded_String "#P TERMINATED" at (x-0x30, y)
//    instead.
//
// The HUMAN's MOTION DETECTOR (weapon record 13) is not these marks but
// FUN_0011ff00, a top-down plot on the scanner's own screen (scan()):
//   WEAPON13.CFA (72 x 82)   x 19..59, y 12..33: the screen
//   each mover / shooter / driver / machine, 128 units a pixel; the one
//   nearest the line ahead is the target; the holder at (39, 32) facing up;
//   the target's name at (39, 38).
// The sweep (WEAPON13.CFA's 7 frames at record 13's 18 a second) plays
// MOTLOOP2.RAW each time it starts over (ScannerSweep).

#include <cmath>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "retroeng/core/math.h"
#include "retroeng/render/rectangle.h"
#include "gameplay/weapons/scanner.h"
#include "net/dm_avatar.h"

namespace skynet::net {

using retroeng::Mat4;
using retroeng::Vec2;
using retroeng::Vec3;
using retroeng::Vec4;
using weapons::Scanner;
using weapons::ScannerBlip;
using weapons::ScannerPlot;
using weapons::ScannerPoint;
using weapons::ScannerSweep;

/// One player the motion detector marks: where on the screen (pixels), how far
/// (world units), the name as the scanner prints it, and whether the body is
/// dead.
struct DetectorMark {
    Vec2 at;
    float distance = 0.0f;
    std::string name;
    bool dead = false;
};

class MotionDetector {
public:
    /// DOS 0x32 .. 0x9c4 (0x132b72: jg past 2500, jl under 50): nothing is
    /// marked inside 50 units nor past 2500.
    static constexpr float near = 50.0f;
    static constexpr float far = 2500.0f;

    /// World units a metre in the read-out (0x28).
    static constexpr float units_per_metre = 40.0f;

    /// The marked point stands this far above the feet
    /// (motion_detector.gd).
    static constexpr float lift = 50.0f;

    /// The dot's side in DOS pixels.
    static constexpr float dot_dos_pixels = 3.0f;

    /// Half the flash window under the crosshair, as fractions of the screen:
    /// DOS x 0x8d..0xb3 of 320, and 20 of 200 rows each way.
    static constexpr float flash_half_width =
        (0xb3 - 0x8d) / 2.0f / 320.0f;
    static constexpr float flash_half_height = 20.0f / 200.0f;

    /// Palette 0xb8 of SKYNET.COL, and 0xb4 (the same green, lit) for the
    /// flash.
    static const Vec4 colour;
    static const Vec4 lit;

    /// What the scanner marks from `eye`: the visible bodies inside the range
    /// whose point projects (through `view_projection`) into the view, the
    /// `width` x `view_height` pixels above the panel.
    static std::vector<DetectorMark> marks(
        const std::vector<const DmAvatar*>& avatars, const Vec3& eye,
        const Mat4& view_projection, float width, float view_height,
        float screen_height);

    /// The range read-out: whole metres, then "M".
    static std::string range(float distance);

    /// A mark under the crosshair flashes: lit for 4 of every 8 frames at 60 a
    /// second.
    static bool flashes(const Vec2& at, const Vec2& crosshair, float width,
                        float height, double clock);

    /// The scanner's plot for a holder at `eye` facing `yaw` (the player's:
    /// ahead -sin, -cos): the others who move, shoot, drive or are machines,
    /// rotated into the holder's frame and clipped to screen; the one nearest
    /// the line ahead (|x| <= ahead, smallest |x|, then the nearest, not past
    /// the screen's top) is the target.
    static ScannerPlot scan(const std::vector<const DmAvatar*>& avatars,
                            const Vec3& eye, float yaw);

    /// The scanner is in the hand of `avatar` (its pose's word).
    static bool holds(const DmAvatar& avatar);

private:
    /// 0x1200f1: present, and driving (0x20), moving, firing or holding a
    /// scanner (0x10) or a machine (0x400).
    static bool shows(const DmAvatar& avatar);

    /// flag_moving | flag_firing | flag_scanner.
    static constexpr int mover = DmProtocol::flag_moving |
                                 DmProtocol::flag_firing |
                                 DmProtocol::flag_scanner;
};

/// The others' scanners heard here: DOS sends the holder's sweep sound to
/// every machine (FUN_00122e41 -> FUN_00119209). The wire carries
/// DmProtocol::flag_scanner instead, and each machine runs a sweep per holder:
/// a beep at the holder as the scanner comes into the hand and once a sweep
/// after.
class ScannerBeeps {
public:
    /// Advances `seconds`; the holders whose sweep beeps now.
    std::vector<const DmAvatar*> tick(
        const std::vector<const DmAvatar*>& avatars, float seconds);

private:
    std::map<int, ScannerSweep> sweeps_;
    std::vector<const DmAvatar*> due_;
    std::set<int> seen_;
};

}  // namespace skynet::net
