#include "editor/graph_camera.h"

#include <algorithm>

namespace skynet::editor {

void GraphCamera::zoom_at(const retroeng::Vec2& screen, float factor) {
    const retroeng::Vec2 anchor = to_graph(screen);
    zoom_ = std::clamp(zoom_ * factor, min_zoom, max_zoom);
    offset = screen - origin - anchor * zoom_;
}

void GraphCamera::fit(const retroeng::Vec2& min, const retroeng::Vec2& max) {
    const retroeng::Vec2 extent{std::max(max.x - min.x, 1.0f),
                                std::max(max.y - min.y, 1.0f)};
    const float zoom =
        std::min(size.x / extent.x, size.y / extent.y) * fit_margin;
    zoom_ = std::clamp(zoom, min_zoom, fit_max_zoom);
    centre_on((min + max) * 0.5f);
}

}  // namespace skynet::editor
