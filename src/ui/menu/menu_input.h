#pragma once

// Port of SkyNet.Game/Menu/MenuInput.cs: one frame of menu input, the fixed
// menu keys (arrows, Enter, Esc; the d-pad, A, B), the pointer in canvas units
// and its clicks, and the control pressed this frame (for rebinding). Built
// from the engine's Input by from(), or by hand in tests.

#include <functional>
#include <optional>
#include <string>

#include "retroeng/core/math.h"

namespace retroeng::platform {
class Input;
}  // namespace retroeng::platform

namespace skynet::menu {

struct MenuInput {
    bool up = false;
    bool down = false;
    bool left = false;
    bool right = false;
    bool accept = false;
    bool back = false;

    /// The pointer on the canvas; nullopt when it did not move.
    std::optional<retroeng::Vec2> pointer;
    bool click = false;
    /// The left button (or a finger) held now: a drag goes on while it is.
    bool held = false;
    /// Wheel notches this frame, up positive.
    float wheel = 0.0f;
    /// Text typed this frame.
    std::string typed;
    /// Backspace this frame (a text field's erase).
    bool erase = false;
    /// The key or mouse button pressed this frame by its binding name, "" when
    /// none.
    std::string control;
    /// The gamepad button pressed this frame by its binding name, "" when
    /// none.
    std::string pad_control;

    /// This frame's menu input; `to_canvas` maps window coordinates to the
    /// canvas (the renderer's canvas point).
    static MenuInput from(
        const retroeng::platform::Input& input,
        const std::function<retroeng::Vec2(float, float)>& to_canvas);
};

}  // namespace skynet::menu
