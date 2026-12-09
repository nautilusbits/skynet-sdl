#include "app/touch_places.h"

#include <algorithm>

#include "retroeng/platform/touch_controls.h"
#include "retroeng/platform/window.h"

#include "gameplay/campaign/campaign_controls.h"
#include "settings/menu_settings.h"
#include "ui/hud/touch_layout.h"

namespace skynet::app {

namespace {

using retroeng::Vec2;
using retroeng::platform::Window;
using settings::MenuSettings;

/// TOUCH LAYOUT's places kept on the window's screen (a hand-edited file may
/// put them off it).
hud::TouchLayout placed(const MenuSettings& s, Window& window) {
    hud::TouchLayout layout(s.touch_layout);
    if (const retroeng::platform::TouchControls* touch =
            window.touch_settings()) {
        layout.fit(hud::TouchLayout::room(*touch, TouchPlaces::pixels(window),
                                          s.hud_style));
    }
    return layout;
}

}  // namespace

Vec2 TouchPlaces::pixels(const Window& window) {
    const retroeng::platform::Resolution size = window.size();
    return Vec2{static_cast<float>(size.width),
                static_cast<float>(size.height)};
}

void TouchPlaces::apply(const MenuSettings& s,
                        campaign::CampaignControls& controls, Window& window) {
    placed(s, window).apply(controls.actions, window.touch_settings());
}

retroeng::render::RectF TouchPlaces::area(Window& window, int height) {
    // The pause button at the top is left out: the MODERN HUD keeps its
    // message box off the rest.
    retroeng::render::RectF area;
    retroeng::platform::TouchControls* touch = window.touch();
    if (touch == nullptr) {
        return area;
    }

    // The engine's layout is in window pixels; the HUD's in the frame's.
    const Vec2 size = pixels(window);
    const float to_frame =
        static_cast<float>(height) / std::max(size.y, 1.0f);
    for (const retroeng::platform::TouchButton& button :
         touch->layout(size)) {
        const retroeng::render::RectF framed{
            button.area.x * to_frame, button.area.y * to_frame,
            button.area.width * to_frame, button.area.height * to_frame};
        if (framed.top() < static_cast<float>(height) / 2.0f) {
            continue;
        }
        if (area.is_empty()) {
            area = framed;
            continue;
        }
        const float x0 = std::min(area.x, framed.x);
        const float y0 = std::min(area.y, framed.y);
        const float x1 = std::max(area.right(), framed.right());
        const float y1 = std::max(area.bottom(), framed.bottom());
        area = retroeng::render::RectF{x0, y0, x1 - x0, y1 - y0};
    }
    return area;
}

}  // namespace skynet::app
