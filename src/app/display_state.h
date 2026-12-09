#pragma once

// DISPLAY's window and VSync: how the run opened them and what was applied
// last (AppHost.cs's `applied`): the settings' own, even while this run's
// command line holds them.

#include <vector>

#include "retroeng/platform/window.h"
#include "retroeng/render/renderer.h"

namespace skynet::settings {
struct MenuSettings;
}

namespace skynet::app {

struct Options;

class DisplayState {
public:
    explicit DisplayState(retroeng::platform::Window& window)
        : window_(window) {}

    /// Creates the window: the chosen size, or the whole desktop; the command
    /// line's size and fullscreen are for this run only, never saved. False:
    /// it does not open.
    bool open(const Options& options, const settings::MenuSettings& settings,
              retroeng::platform::Visibility visibility);
    /// The renderer's VSync at the start (--novsync for this run), and the
    /// hidden window's size.
    void start_renderer(retroeng::render::Renderer& renderer,
                        const Options& options,
                        const settings::MenuSettings& settings);

    /// The window and fullscreen when they change from what was applied: this
    /// run's command line holds until the player picks something else.
    void apply_window(const settings::MenuSettings& settings);
    /// The same for VSync.
    void apply_vsync(retroeng::render::Renderer& renderer,
                     const settings::MenuSettings& settings);
    /// A mode for now (a timedemo's OFF), as the swapchain takes it.
    void use_vsync(retroeng::render::Renderer& renderer,
                   retroeng::render::VSync mode) const;
    /// The VSync modes the swapchain takes (probed at the start).
    const std::vector<retroeng::render::VSync>& vsync_modes() const {
        return vsync_modes_;
    }

private:
    retroeng::platform::Window& window_;
    retroeng::platform::DisplaySetup applied_{};
    retroeng::render::VSync applied_vsync_ = retroeng::render::VSync::On;
    std::vector<retroeng::render::VSync> vsync_modes_{
        retroeng::render::VSync::On};
};

}  // namespace skynet::app
