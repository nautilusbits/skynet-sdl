#pragma once

// Port of SkyNet.App/AppHost.Stereo.cs: the 3D VIEW: the frame's stereo
// output, the eyes' rig, the phone viewer's lens, the head tracking and the
// screen's brightness, from the settings or this run's command line.

#include <optional>
#include <string>

#include "retroeng/render/screen_brightness.h"
#include "retroeng/render/stereo.h"


namespace retroeng::commands {
class CommandRegistry;
}
namespace retroeng::platform {
class Window;
}
namespace skynet::settings {
struct MenuSettings;
}

namespace skynet::app {

struct Options;

class StereoView {
public:
    StereoView(const Options& options, settings::MenuSettings& settings,
               const std::string& settings_path,
               retroeng::platform::Window& window);

    /// The stereo output of this frame: --stereo, else the setting; the phone
    /// viewer's with its lens (--viewer, else the setting's) and the screen's
    /// width (--screen-mm, else the phone's).
    retroeng::render::StereoOutput output();
    /// The eyes' rig from the settings (world units); --canvas-depth for this
    /// run.
    retroeng::render::StereoRig rig() const;
    /// The head tracking and its aim (--head / --aim, else the settings), the
    /// phone viewer's tap-to-fire touch and the screen's brightness.
    void apply_frame(const retroeng::render::StereoOutput& stereo);
    /// 3D VIEW changing the mode ends --stereo's for this run.
    void apply(const settings::MenuSettings& settings);

    /// The console's `stereo`, `viewer` and `head`: show or set the stereo
    /// output, the phone viewer's lens and the head tracking (saved, as the
    /// rest of the settings the console changes).
    void register_commands(retroeng::commands::CommandRegistry& commands);

private:
    void register_stereo(retroeng::commands::CommandRegistry& commands);
    void register_viewer(retroeng::commands::CommandRegistry& commands);
    void register_head(retroeng::commands::CommandRegistry& commands);
    /// The 3D VIEW settings into the settings file (an interactive run only).
    void save() const;

    const Options& options_;
    settings::MenuSettings& settings_;
    const std::string& settings_path_;
    retroeng::platform::Window& window_;
    /// --stereo's output for this run (not saved), until the console's
    /// `stereo` or the setting's change.
    std::optional<retroeng::render::StereoOutput> run_;
    bool run_read_ = false;
    /// The settings' stereo mode last applied.
    std::string applied_;
    /// 3D VIEW's BACKLIGHT on the platform's window: the platform's hook
    /// (Android); the desktop has none.
    retroeng::render::WindowBrightness brightness_;
};

}  // namespace skynet::app
