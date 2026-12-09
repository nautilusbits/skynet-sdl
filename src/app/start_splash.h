#pragma once

// Port of SkyNet.App/AppHost.Splash.cs: the start-up splash, a small window of
// its own while the device, the shaders and the map load, and where the hidden
// main window is on its way to being seen.
//
//   open -> status... -> 8 frames presented hidden -> window shown
//                     -> its first visible frame -> splash closed

#include <memory>
#include <string>

namespace retroeng::platform {
class SplashWindow;
class Window;
}  // namespace retroeng::platform

namespace skynet::formats {
class GameData;
}

namespace skynet::app {

class StartSplash {
public:
    StartSplash();
    ~StartSplash();

    /// The splash with `data`'s title art; no display for it: `window` shows
    /// itself at once.
    void open(formats::GameData& data, retroeng::platform::Window& window);
    bool is_up() const noexcept { return splash_ != nullptr; }

    /// A loading stage's line, logged (nothing once it is gone).
    void status(const std::string& status);
    /// A line not logged.
    void line(const std::string& text);
    /// A bake's count: straight on the splash (C#: no log line per count).
    void count(const std::string& text);

    /// Main, after each present: the hidden window shown after eight frames,
    /// the splash gone after the next.
    void presented(retroeng::platform::Window& window);

private:
    std::unique_ptr<retroeng::platform::SplashWindow> splash_;
    bool window_revealed_ = false;
    /// Frames presented while hidden (dropped) before the window shows.
    int hidden_frames_ = 0;
};

}  // namespace skynet::app
