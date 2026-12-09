// Port of SkyNet.Game/Automap/AutomapScreen.cs.

#include "ui/automap/automap_screen.h"

#include <cmath>

namespace skynet::automap {
namespace {

/// The buttons' right edges (DOS pixels): 47, 93, 139, 185, 231, 277, 320.
constexpr int ends[] = {47, 93, 139, 185, 231, 277, 320};

}  // namespace

void AutomapScreen::open(const Vec3& eye, float yaw, const Vec3& forward) {
    camera_.open(eye, yaw, forward);
    hovered_ = AutomapButton::None;
    open_ = true;
}

void AutomapScreen::update(const AutomapInput& input, float seconds) {
    if (!open_) {
        return;
    }

    if (input.close) {
        close();
        return;
    }

    if (input.pointer.has_value()) {
        hovered_ = button_at(*input.pointer);
    }

    if (hovered_ == AutomapButton::Exit && input.click) {
        close();
        return;
    }

    AutomapKeys keys = input.keys;
    if (input.held) {
        keys |= keys_of(hovered_);
    }

    camera_.step(keys, seconds);
}

AutomapButton AutomapScreen::button_at(const Vec2& at) {
    if (at.y < 0.0f || at.y >= static_cast<float>(bar_height) || at.x < 0.0f) {
        return AutomapButton::None;
    }

    for (int i = 0; i < 7; ++i) {
        if (at.x < static_cast<float>(ends[i])) {
            return static_cast<AutomapButton>(i);
        }
    }
    return AutomapButton::None;
}

const int* AutomapScreen::button_ends() { return ends; }

AutomapKeys AutomapScreen::keys_of(AutomapButton button) {
    switch (button) {
        case AutomapButton::TurnLeft:
            return AutomapKeys::TurnLeft;
        case AutomapButton::TurnRight:
            return AutomapKeys::TurnRight;
        case AutomapButton::TiltUp:
            return AutomapKeys::TiltUp;
        case AutomapButton::TiltDown:
            return AutomapKeys::TiltDown;
        case AutomapButton::ZoomIn:
            return AutomapKeys::ZoomIn;
        case AutomapButton::ZoomOut:
            return AutomapKeys::ZoomOut;
        default:
            return AutomapKeys::None;
    }
}

}  // namespace skynet::automap
