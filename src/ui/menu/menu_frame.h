#pragma once

// Port of SkyNet.Game/Menu/MenuFrame.cs: where DOS pixels of the 320 x 200
// menu screen land on the renderer's canvas. The plain frame stretches the
// screen over the whole window (as the Godot port's full-rect title and bar);
// a panel() frame scales a dialog uniformly with the window and centres it.
// Edges fall on whole screen pixels and text is drawn at the nearest whole
// scale (text_scale()), so the art stays nearest-sampled and the fonts crisp.
// Menu rectangles are in DOS pixels; the canvas is
// Renderer::canvas_height units high. Plain maths, no GPU: tests build one for
// any size.

#include "retroeng/core/math.h"
#include "retroeng/render/rectangle.h"
#include "retroeng/render/renderer.h"

namespace skynet::menu {

struct MenuFrame {
    static constexpr int screen_width = 320;
    static constexpr int screen_height = 200;

    /// The Godot port's canvas (1280 x 720, stretched to the window keeping
    /// its aspect): its panel scales are in its pixels.
    static constexpr float godot_width = 1280.0f;
    static constexpr float godot_height = 720.0f;

    /// The screen of a canvas `canvas_width` units wide on a target `height`
    /// pixels high: in stereo an eye's (the viewer's: half the frame's width).
    static MenuFrame for_canvas(float canvas_width, int height);

    MenuFrame() = default;
    MenuFrame(int width, int height);

    int width = 0;
    int height = 0;

    /// Screen pixels of DOS (0, 0).
    float origin_x = 0.0f;
    float origin_y = 0.0f;

    /// Screen pixels per DOS pixel across and down.
    float scale_x = 1.0f;
    float scale_y = 1.0f;

    /// Canvas units per screen pixel.
    float unit() const;

    /// Screen pixels per font pixel: the nearest whole number to the art's
    /// scale.
    int text_scale() const;

    /// Canvas units one font pixel (or a 1-pixel outline) covers.
    float pixel() const;

    /// A dialog of `dos` (its DOS rectangle) scaled uniformly by the Godot
    /// port's `factor` for its 1280 x 720 canvas, centred on the window.
    MenuFrame panel(const retroeng::render::Rect& dos, float factor) const;

    /// A DOS x (or y) in whole screen pixels.
    float screen_x(float x) const;
    float screen_y(float y) const;

    /// A DOS rectangle on the canvas, its edges on whole screen pixels.
    retroeng::render::RectF canvas(float x, float y, float w, float h) const;
    retroeng::render::RectF canvas(const retroeng::render::Rect& r) const;

    retroeng::Vec2 canvas_point(float x, float y) const;

    /// The whole window on the canvas.
    retroeng::render::RectF window() const;

    /// A canvas point (the pointer, Renderer::canvas_point()) in DOS pixels.
    retroeng::Vec2 to_dos(retroeng::Vec2 canvas) const;
};

}  // namespace skynet::menu
