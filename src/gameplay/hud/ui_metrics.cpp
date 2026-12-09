#include "gameplay/hud/ui_metrics.h"

#include <algorithm>
#include <cmath>

#include "retroeng/render/renderer.h"

namespace skynet::hud {

float UiMetrics::px_per_mm(int width_px, float width_mm, UiScale mode) {
    if (mode == UiScale::X1) {
        return 0.0f;
    }

    const bool known = width_mm > 0.0f && width_px > 0;
    if (!known && mode == UiScale::Auto) {
        return 0.0f;
    }

    const float measured =
        known ? std::clamp(static_cast<float>(width_px) / width_mm,
                           min_px_per_mm, max_px_per_mm)
              : desktop_px_per_mm;
    const float factor = mode == UiScale::X1_5
                             ? 1.5f
                             : mode == UiScale::X2 ? 2.0f : 1.0f;
    return measured * factor;
}

int UiMetrics::text_pixel(int base_scale, int line_px, float px_per_mm) {
    if (px_per_mm <= 0.0f || line_px <= 0) {
        return base_scale;
    }

    return std::max(base_scale,
                    static_cast<int>(std::ceil(min_text_mm * px_per_mm /
                                               static_cast<float>(line_px))));
}

float UiMetrics::console_pixel(int height, int line_px, float px_per_mm) {
    const int pixels = std::max(
        1, static_cast<int>(std::round(static_cast<float>(height) / 720.0f -
                                       0.01f)));
    return static_cast<float>(text_pixel(pixels, line_px, px_per_mm)) *
           retroeng::render::Renderer::canvas_height /
           static_cast<float>(std::max(height, 1));
}

float UiMetrics::fov_y(float fov_y_value, float aspect) {
    if (aspect >= base_aspect || aspect <= 0.0f) {
        return fov_y_value;
    }

    return 2.0f * std::atan(std::tan(fov_y_value / 2.0f) * base_aspect /
                            aspect);
}

const char* ui_scale_name(UiScale scale) {
    switch (scale) {
        case UiScale::X1:
            return "1X";
        case UiScale::X1_5:
            return "1.5X";
        case UiScale::X2:
            return "2X";
        case UiScale::Auto:
        default:
            return "AUTO";
    }
}

}  // namespace skynet::hud
