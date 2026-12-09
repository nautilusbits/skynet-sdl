#pragma once

// Port of SkyNet.Game/Hud/TouchView.cs: draws the on-screen controls in the
// HUD's green-on-dark. Each button a dim box with bright corner brackets and
// a pixel icon (FIRE a crosshair, JUMP an arrow, WPN+/- chevrons, pause two
// bars) or its word, filled green while held; the stick a dotted ring and a
// knob, faint at rest. The game shows through (the boxes are a third opaque).
//
//   +-    -+
//      +        FIRE: crosshair and a small label
//    FIRE
//   +-    -+

#include <string>
#include <utility>

#include "retroeng/core/math.h"
#include "retroeng/render/rectangle.h"

namespace retroeng::platform {
class TouchControls;
}

namespace retroeng::render {
class BitmapFont;
class Renderer;
}  // namespace retroeng::render

namespace skynet::hud {

class TouchView {
public:
    /// How a button is drawn.
    enum class Shade { Idle, Held, Selected };

    /// The engine's pause button's label: its icon only.
    static constexpr const char* pause_label = "||";

    /// The play frame's controls (window pixels -> the canvas). `screen` is
    /// the window's size in pixels; `font` the words' (null: icons only).
    static void draw(retroeng::render::Renderer& renderer,
                     retroeng::platform::TouchControls& touch,
                     const retroeng::Vec2& screen,
                     retroeng::render::BitmapFont* font);

    /// The stick's ring centre and knob in canvas units. `screen` is the
    /// window's pixels, the unit of the engine's fingers: e.g. a finger at
    /// 1000,700 of a 2376x1060 window is drawn at 1000,700 x
    /// canvas_height/1060, also when the frame is smaller (a render scale).
    static std::pair<retroeng::Vec2, retroeng::Vec2> stick_drawn(
        const retroeng::platform::TouchControls& touch,
        const retroeng::Vec2& screen);

    /// A button in canvas units: its box, brackets, and icon or word.
    static void button(retroeng::render::Renderer& renderer,
                       const retroeng::render::RectF& area,
                       const std::string& label, Shade shade,
                       retroeng::render::BitmapFont* font, float line,
                       float unit);

    /// The stick in canvas units: a dotted ring of the full push and the
    /// knob.
    static void stick(retroeng::render::Renderer& renderer,
                      const retroeng::Vec2& centre, const retroeng::Vec2& knob,
                      float radius, float line, Shade shade);
};

}  // namespace skynet::hud
