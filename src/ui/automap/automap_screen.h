#pragma once

// Port of SkyNet.Game/Automap/AutomapScreen.cs: the automap (SKYNET.EXE v1.01
// FUN_0013dc00, the CONTROLS AUTOMAP key, Tab): a full screen that pauses the
// game. Its bar's buttons (table 0x5f2c6, all 17 high) repeat every frame while
// the left button holds them, as DOS's handler runs each frame; the hovered one
// is lit (MAPBTN.CFA). Esc, the automap key or EXIT closes it.
//
//   0      47     93     139    185    231    277   320
//   | <-   | ->   | up   | down | +    | -    | EXIT |  MAPBAR1.IMG, y 0..17

#include <optional>

#include "retroeng/core/math.h"
#include "gameplay/automap/automap_camera.h"

namespace skynet::automap {

using retroeng::Vec2;
using retroeng::Vec3;

/// MAPBAR1.IMG's buttons, left to right (MAPBTN.CFA's frames); None: off the
/// bar.
enum class AutomapButton {
    None = -1,
    TurnLeft,
    TurnRight,
    TiltUp,
    TiltDown,
    ZoomIn,
    ZoomOut,
    Exit,
};

/// One frame of the automap's input: the held controls, a close (Esc, the
/// automap key, the pad's B), and the pointer in DOS pixels with the left
/// button.
struct AutomapInput {
    AutomapKeys keys = AutomapKeys::None;
    bool close = false;
    /// The pointer on the 320 x 200 screen; nullopt when it is not over the
    /// window.
    std::optional<Vec2> pointer;
    /// The left button went down this frame.
    bool click = false;
    /// The left button is held.
    bool held = false;
};

class AutomapScreen {
public:
    /// The bar's height (MAPBAR1.IMG; MAPGRID.IMG starts under it).
    static constexpr int bar_height = 17;

    AutomapCamera& camera() { return camera_; }
    const AutomapCamera& camera() const { return camera_; }

    bool is_open() const { return open_; }
    AutomapButton hovered() const { return hovered_; }

    /// Opens on the soldier's eye and look (AutomapCamera::open).
    void open(const Vec3& eye, float yaw, const Vec3& forward);

    void close() { open_ = false; }

    /// One frame: a close, the bar under the pointer, then the controls held.
    void update(const AutomapInput& input, float seconds);

    /// Puts the screen where another one stood (a frame's snapshot).
    void restore(bool open, float orbit, float pitch, float distance,
                 const Vec3& target, float heading, int hovered) {
        open_ = open;
        camera_.restore(orbit, pitch, distance, target, heading);
        hovered_ = static_cast<AutomapButton>(hovered);
    }

    /// The button under a DOS pixel.
    static AutomapButton button_at(const Vec2& at);

    /// The bars' button right edges (DOS pixels).
    static const int* button_ends();

private:
    static AutomapKeys keys_of(AutomapButton button);

    AutomapCamera camera_;
    bool open_ = false;
    AutomapButton hovered_ = AutomapButton::None;
};

}  // namespace skynet::automap
