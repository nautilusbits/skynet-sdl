#pragma once

// G8b: the on-screen controls' places on the window (TOUCH LAYOUT) and the
// area they cover.

#include "retroeng/core/math.h"
#include "retroeng/render/rectangle.h"

namespace retroeng::platform {
class Window;
}
namespace skynet::campaign {
class CampaignControls;
}
namespace skynet::settings {
struct MenuSettings;
}

namespace skynet::app {

class TouchPlaces {
public:
    /// The window's size in pixels (the engine's fingers' unit).
    static retroeng::Vec2 pixels(const retroeng::platform::Window& window);
    /// TOUCH LAYOUT's places on the controls at once: the buttons, the stick
    /// and the pause button.
    static void apply(const settings::MenuSettings& s,
                      campaign::CampaignControls& controls,
                      retroeng::platform::Window& window);
    /// The on-screen buttons' area in the lower half of a frame `height` lines
    /// tall, for the MODERN HUD's message box; empty without touch controls.
    static retroeng::render::RectF area(retroeng::platform::Window& window,
                                        int height);
};

}  // namespace skynet::app
