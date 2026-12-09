#pragma once

// The data half of SkyNet.Game/Menu/DisplayScreen.cs: what the display offers
// (DisplayModes), the window choice tried before it is kept (DisplayChoice)
// and the DISPLAY screen's lists and steps (DisplayOptions). Plain arithmetic
// over the engine's Resolution and WindowMode, no SDL and no GPU, so tests can
// step the rows without a display. (The screen itself is display_screen.h.)

#include <algorithm>
#include <array>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "retroeng/platform/display.h"
#include "retroeng/render/gpu_backend.h"
#include "retroeng/render/renderer.h"
#include "settings/menu_settings.h"

namespace skynet::menu {

using retroeng::platform::Resolution;
using retroeng::render::VSync;

/// What the display offers: its desktop mode, its usable area (no task bar),
/// the sizes of its own modes (exclusive fullscreen) and the VSync modes its
/// swapchain takes (Android's Vulkan often only ON).
struct DisplayModes {
    Resolution desktop;
    Resolution usable;
    std::vector<Resolution> fullscreen;
    std::vector<VSync> vsync{VSync::Off, VSync::On, VSync::Adaptive};

    /// A 1920 x 1080 desktop with no modes of its own (tests, a display SDL
    /// cannot read).
    static DisplayModes fallback() {
        return DisplayModes{Resolution{1920, 1080}, Resolution{1920, 1040}, {}};
    }
};

/// The window part of the settings, chosen on the DISPLAY screen and tried
/// with APPLY before it is kept: the mode, the window's size, exclusive
/// fullscreen's size (nullopt: the desktop's).
struct DisplayChoice {
    WindowMode mode = WindowMode::Windowed;
    Resolution window;
    std::optional<Resolution> fullscreen;

    static DisplayChoice from(const settings::MenuSettings& s) {
        return DisplayChoice{s.window_mode, s.window_size(), s.fullscreen_size()};
    }

    void apply_to(settings::MenuSettings& s) const {
        s.window_mode = mode;
        s.set_window_size(window);
        s.set_fullscreen_size(fullscreen);
    }

    /// The size the RESOLUTION row shows: the window's, the desktop's
    /// (borderless), or the fullscreen mode's.
    Resolution shown(const DisplayModes& modes) const {
        switch (mode) {
            case WindowMode::Windowed:
                return window;
            case WindowMode::Borderless:
                return modes.desktop;
            default:
                return fullscreen.value_or(modes.desktop);
        }
    }

    bool operator==(const DisplayChoice& other) const {
        const bool same_fullscreen = fullscreen.has_value() ==
                                         other.fullscreen.has_value() &&
                                     (!fullscreen ||
                                      *fullscreen == *other.fullscreen);
        return mode == other.mode && window == other.window &&
               same_fullscreen;
    }
    bool operator!=(const DisplayChoice& other) const {
        return !(*this == other);
    }
};

/// The DISPLAY screen's lists and steps, without SDL or the GPU.
class DisplayOptions {
public:
    static const std::array<std::string_view, 3>& mode_names() {
        static const std::array<std::string_view, 3> names{
            {"WINDOWED", "BORDERLESS", "FULLSCREEN"}};
        return names;
    }

    /// The sizes RESOLUTION steps through: windowed, the 4:3 / 16:9 / 16:10
    /// presets that fit the usable area and the window's own size; borderless,
    /// the desktop's only; fullscreen, the display's modes (the desktop's when
    /// SDL lists none), smallest first.
    static std::vector<Resolution> sizes(WindowMode mode,
                                         const DisplayModes& modes,
                                         const Resolution& window) {
        switch (mode) {
            case WindowMode::Windowed:
                return retroeng::platform::resolutions::windowed(modes.usable,
                                                                 window);
            case WindowMode::Borderless:
                return {modes.desktop};
            default: {
                if (modes.fullscreen.empty()) {
                    return {modes.desktop};
                }
                std::vector<Resolution> list = modes.fullscreen;
                std::sort(list.begin(), list.end(),
                          [](const Resolution& a, const Resolution& b) {
                              if (a.area() != b.area()) {
                                  return a.area() < b.area();
                              }
                              return a.width < b.width;
                          });
                list.erase(std::unique(list.begin(), list.end(),
                                       [](const Resolution& a,
                                          const Resolution& b) {
                                           return a == b;
                                       }),
                           list.end());
                return list;
            }
        }
    }

    static DisplayChoice step_mode(const DisplayChoice& c, int step) {
        DisplayChoice next = c;
        next.mode = static_cast<WindowMode>(
            wrap(static_cast<int>(c.mode) + step,
                 static_cast<int>(mode_names().size())));
        return next;
    }

    /// The next size of the choice's mode (borderless has one: the desktop's).
    static DisplayChoice step_size(const DisplayChoice& c,
                                   const DisplayModes& modes, int step) {
        const std::vector<Resolution> list = sizes(c.mode, modes, c.window);
        const Resolution next =
            retroeng::platform::resolutions::step(list, c.shown(modes), step);
        DisplayChoice out = c;
        switch (c.mode) {
            case WindowMode::Windowed:
                out.window = next;
                break;
            case WindowMode::Fullscreen:
                out.fullscreen = next;
                break;
            default:
                break;
        }
        return out;
    }

    /// The mode a VSync setting runs in: the setting, or what the swapchain
    /// falls back to (OFF -> ADAPTIVE -> ON).
    static VSync in_effect(VSync v, const std::vector<VSync>& supported) {
        return retroeng::render::present_modes::choose(v, [&](VSync m) {
            return std::find(supported.begin(), supported.end(), m) !=
                   supported.end();
        });
    }

    /// The next supported mode from the one in effect: the row never shows a
    /// mode the display does not run.
    static VSync step_vsync(VSync v, int step,
                            const std::vector<VSync>& supported) {
        static const std::array<VSync, 3> all{VSync::Off, VSync::On,
                                              VSync::Adaptive};
        std::vector<VSync> order;
        for (const VSync m : all) {
            if (in_effect(m, supported) == m) {
                order.push_back(m);
            }
        }
        const VSync now = in_effect(v, supported);
        int i = 0;
        for (int k = 0; k < static_cast<int>(order.size()); ++k) {
            if (order[static_cast<std::size_t>(k)] == now) {
                i = k;
                break;
            }
        }
        return order[static_cast<std::size_t>(
            wrap(i + step, static_cast<int>(order.size())))];
    }

    static std::string_view name(VSync v) {
        switch (v) {
            case VSync::Off:
                return "OFF";
            case VSync::Adaptive:
                return "ADAPTIVE";
            default:
                return "ON";
        }
    }

    /// RENDER SCALE's values: AUTO first, then the fixed ones.
    static std::vector<int> scale_order() {
        std::vector<int> order{retroeng::render::Renderer::auto_scale};
        for (int scale : retroeng::render::Renderer::scales) {
            order.push_back(scale);
        }
        return order;
    }

    static int step_scale(int scale, int step) {
        const std::vector<int> order = scale_order();
        int i = -1;
        for (int k = 0; k < static_cast<int>(order.size()); ++k) {
            if (order[static_cast<std::size_t>(k)] == scale) {
                i = k;
                break;
            }
        }
        if (i < 0) {
            return retroeng::render::Renderer::full_scale;
        }
        return order[static_cast<std::size_t>(
            wrap(i + step, static_cast<int>(order.size())))];
    }

    /// RENDER SCALE's box: "50%", or "AUTO 63%" with the scale AUTO picked
    /// (nullopt: "AUTO").
    static std::string scale_name(int scale, std::optional<int> in_use) {
        if (scale != retroeng::render::Renderer::auto_scale) {
            return std::to_string(scale) + "%";
        }
        if (in_use) {
            return "AUTO " + std::to_string(*in_use) + "%";
        }
        return "AUTO";
    }

    static int step_brightness(int brightness, int step) {
        return std::clamp(brightness + step * settings::MenuSettings::brightness_step,
                          settings::MenuSettings::min_brightness,
                          settings::MenuSettings::max_brightness);
    }

    static std::string name(const Resolution& r) {
        return std::to_string(r.width) + " X " + std::to_string(r.height);
    }

private:
    static int wrap(int i, int n) { return (i % n + n) % n; }
};

}  // namespace skynet::menu
