#pragma once

// Port of SkyNet.App/AppHost.Splash.cs: the start-up splash, a small window of
// its own while the device, the shaders and the map load, and where the hidden
// main window is on its way to being seen.
//
//   open -> status... -> 8 frames presented hidden -> window shown
//                     -> its first visible frame -> splash closed

#include <atomic>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>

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
    /// Any thread.
    bool is_up() const noexcept { return up_.load(); }

    /// Any thread. The lines below show at once on main; from another thread
    /// (a load on the split loop's simulation) the last one waits for main's
    /// next presented(): drawing the splash pumps SDL's events, main only.
    ///
    /// A loading stage's line, logged while the splash is up.
    void status(const std::string& status);
    /// A line not logged.
    void line(const std::string& text);
    /// A bake's count: straight on the splash (C#: no log line per count).
    void count(const std::string& text);

    /// Main, after each present: a waiting line shown, the hidden window shown
    /// after eight frames, the splash gone after the next. Off main it throws
    /// (Debug builds).
    void presented(retroeng::platform::Window& window);

    /// Main: the line the splash was last given (tests).
    const std::string& shown() const noexcept { return shown_; }

private:
    /// Whether showing a line also pumps the splash's events (a count).
    enum class LinePump { Skip, Now };

    /// A line from another thread, for main's next step.
    struct Pending {
        std::string text;
        LinePump pump = LinePump::Skip;
    };

    /// Off main: keeps `text` for main and returns true; on main false.
    bool defer(const std::string& text, LinePump pump);
    /// Main: `text` on the splash.
    void show(const std::string& text, LinePump pump);
    /// Main: the line another thread left, if any.
    void show_pending();
    /// Throws off the thread that made it (Debug builds).
    void assert_main() const;

    std::unique_ptr<retroeng::platform::SplashWindow> splash_;
    std::atomic<bool> up_{false};
    std::string shown_;
    bool window_revealed_ = false;
    /// Frames presented while hidden (dropped) before the window shows.
    int hidden_frames_ = 0;
    /// The thread that made it: SDL's main.
    std::thread::id main_ = std::this_thread::get_id();
    std::mutex pending_mutex_;
    std::optional<Pending> pending_;
};

}  // namespace skynet::app
