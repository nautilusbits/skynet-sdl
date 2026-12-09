#pragma once

// Port of SkyNet.Edit/GraphCamera.cs: the node canvas's pan and zoom, graph
// units to screen pixels and back.
//
//   screen = origin + offset + graph * zoom
//   (origin: the canvas's top left on screen; offset: the pan, pixels)

#include "retroeng/core/math.h"

namespace skynet::editor {

class GraphCamera {
public:
    /// Zoom limits: far enough to see a big map's graph, near enough to read a
    /// node.
    static constexpr float min_zoom = 0.15f;
    static constexpr float max_zoom = 2.5f;

    /// The canvas's top left corner on screen.
    retroeng::Vec2 origin;
    /// The canvas's size, pixels.
    retroeng::Vec2 size;
    /// The pan, pixels from `origin` to graph point (0, 0).
    retroeng::Vec2 offset;

    float zoom() const { return zoom_; }

    retroeng::Vec2 to_screen(const retroeng::Vec2& graph) const {
        return origin + offset + graph * zoom_;
    }
    retroeng::Vec2 to_graph(const retroeng::Vec2& screen) const {
        return (screen - origin - offset) / zoom_;
    }

    /// Pans by `pixels`.
    void pan(const retroeng::Vec2& pixels) { offset += pixels; }

    /// Zooms by `factor`, the graph point under `screen` staying put.
    void zoom_at(const retroeng::Vec2& screen, float factor);

    /// Zooms and pans so `min`..`max` (graph units) fills the canvas, centred.
    void fit(const retroeng::Vec2& min, const retroeng::Vec2& max);

    /// Pans so graph point `graph` is in the canvas's middle.
    void centre_on(const retroeng::Vec2& graph) {
        offset = size * 0.5f - graph * zoom_;
    }

private:
    // Fit leaves this share of the canvas around the framed nodes; never zooms
    // past 1:1 for it.
    static constexpr float fit_margin = 0.9f;
    static constexpr float fit_max_zoom = 1.0f;

    float zoom_ = 1.0f;
};

}  // namespace skynet::editor
