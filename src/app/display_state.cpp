#include "app/display_state.h"

#include <string>

#include "retroeng/core/log.h"

#include "app/app_tools.h"
#include "app/options.h"
#include "app/present_mode.h"
#include "settings/menu_settings.h"

namespace skynet::app {

namespace {

using retroeng::Log;
using retroeng::platform::Resolution;

/// The run's size: the command line's, else the settings'.
Resolution run_size(const Options& options,
                    const settings::MenuSettings& settings) {
    return {options.width.value_or(settings.window_width),
            options.height.value_or(settings.window_height)};
}

/// The run's mode: the command line's, else the settings'.
WindowMode run_mode(const Options& options,
                    const settings::MenuSettings& settings) {
    if (options.fullscreen) {
        return WindowMode::Fullscreen;
    }
    return options.width.has_value() || options.height.has_value()
               ? WindowMode::Windowed
               : settings.window_mode;
}

void log_window(WindowMode mode, const Resolution& shown) {
    const char* name =
        mode == WindowMode::Windowed
            ? "Windowed"
            : (mode == WindowMode::Fullscreen ? "Fullscreen" : "Borderless");
    Log::info("Window", std::string(name) + " " + std::to_string(shown.width) +
                            "x" + std::to_string(shown.height));
}

}  // namespace

bool DisplayState::open(const Options& options,
                        const settings::MenuSettings& settings,
                        retroeng::platform::Visibility visibility) {
    const Resolution size = run_size(options, settings);
    const WindowMode mode = run_mode(options, settings);
    retroeng::platform::WindowOptions window_options;
    window_options.resizable = false;
    window_options.visibility = visibility;
    if (!window_.create("SkyNET", size.width, size.height, window_options)) {
        return false;
    }
    // --touch: the on-screen controls on any OS (their layout on the
    // desktop).
    if (options.touch) {
        window_.force_touch();
    }
    // DISPLAY's window, or this run's command line. The settings' own is what
    // was applied even while the command line holds, so a change later is
    // felt (AppHost.cs's `applied`).
    applied_ = AppTools::display_of(settings);
    if (options.fullscreen || options.width || options.height) {
        retroeng::platform::DisplaySetup setup;
        setup.fullscreen = mode == WindowMode::Fullscreen
                               ? retroeng::platform::Fullscreen::Exclusive
                               : retroeng::platform::Fullscreen::Off;
        setup.window = size;
        window_.apply(setup);
    } else {
        window_.apply(applied_);
    }

    log_window(mode, mode == WindowMode::Windowed
                         ? size
                         : (mode == WindowMode::Fullscreen &&
                                    settings.fullscreen_size()
                                ? *settings.fullscreen_size()
                                : window_.desktop().size()));
    return true;
}

void DisplayState::start_renderer(retroeng::render::Renderer& renderer,
                                  const Options& options,
                                  const settings::MenuSettings& settings) {
    // On main before the loop: the renderer's mode reads back at once.
    vsync_modes_ = probe_vsync(renderer);
    std::string modes;
    for (const retroeng::render::VSync mode : vsync_modes_) {
        modes += (modes.empty() ? "" : ", ") +
                 std::string(retroeng::render::present_modes::name(mode));
    }
    Log::info("Render", "Present modes: " + modes);
    use_vsync(renderer, options.no_vsync ? retroeng::render::VSync::Off
                                         : settings.vsync);
    applied_vsync_ = settings.vsync;
    // A hidden window draws offscreen at 1280 x 960, or at the size this run
    // asked for (AppHost.cs).
    if (options.width || options.height) {
        const Resolution size = run_size(options, settings);
        renderer.set_hidden_size({size.width, size.height});
    }
}

void DisplayState::apply_window(const settings::MenuSettings& settings) {
    const retroeng::platform::DisplaySetup display =
        AppTools::display_of(settings);
    if (display == applied_) {
        return;
    }

    window_.apply(display);
    applied_ = display;
    log_window(settings.window_mode,
               settings.window_mode == WindowMode::Windowed
                   ? settings.window_size()
                   : (settings.fullscreen_size()
                          ? *settings.fullscreen_size()
                          : window_.desktop().size()));
}

void DisplayState::apply_vsync(retroeng::render::Renderer& renderer,
                               const settings::MenuSettings& settings) {
    // --novsync (and a timedemo's) holds until the player picks another.
    if (settings.vsync != applied_vsync_) {
        use_vsync(renderer, settings.vsync);
    }
    applied_vsync_ = settings.vsync;
}

void DisplayState::use_vsync(retroeng::render::Renderer& renderer,
                             retroeng::render::VSync mode) const {
    set_vsync(renderer, mode, vsync_modes_);
}

}  // namespace skynet::app
