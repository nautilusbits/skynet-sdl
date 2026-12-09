#pragma once

// Port of SkyNet.Edit/SplashScreen.cs: the start-up splash's stages. A small
// window of its own (the engine's SplashWindow: title art, name, versions, one
// status line) while the main window loads hidden. Each stage redraws the
// status (no threads); close comes once the main window is shown with its
// first frame:
//
//   main ─step(Data)─► ctor ─step(Renderer)─► open ─step(Mission)─► show
//   ─step(Map)─► apply_look ─step(Shaders)─► first frame shown ─► close

#include <chrono>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "retroeng/platform/splash_window.h"
#include "formats/game_data.h"

namespace skynet::editor {

class EditorPrefs;

/// How the run asked for the splash: a plain start, an automated run
/// (--offscreen, --capture, --script, the batch checks) that skips it, or
/// --splash forcing it.
enum class SplashRequest { Normal, Automated, Forced };

class SplashScreen {
public:
    static constexpr const char* data = "Loading data...";
    static constexpr const char* renderer = "Starting the renderer...";
    static constexpr const char* map = "Building map...";
    static constexpr const char* shaders = "Compiling shaders...";

    /// The splash's name line.
    static constexpr const char* title = "SkyNetEdit";

    /// `present` shows a status; `close` takes the splash down.
    using Present = std::function<void(const std::string&)>;
    using Close = std::function<void()>;
    explicit SplashScreen(Present present, Close close = {});

    /// Whether the splash shows: forced always, automated never, else as the
    /// preference says.
    static bool shows(SplashRequest request, const EditorPrefs& prefs);

    /// The version line: "v0.38.0 (2026-10-19) - RetroEng 0.29.0", Future
    /// Shock's data named.
    static std::string version(formats::GameKind game);

    /// --splash file.bmp: the picture the splash window gets (its text is the
    /// engine's, drawn on top).
    static void save_shot(
        const std::string& path,
        const std::optional<retroeng::platform::SplashImage>& art);

    /// "Opening mission 3..." (Future Shock's named).
    static std::string mission(int number, formats::GameKind game);

    /// "Opening arena MAP.300...".
    static std::string arena(int number);

    /// The status line now; nullopt before the first step.
    const std::optional<std::string>& status() const { return status_; }

    /// The statuses shown, in order.
    const std::vector<std::string>& shown() const { return shown_; }

    /// False once the editor is ready.
    bool is_open() const { return open_; }

    /// A stage begins: its status presented (nothing once closed).
    void step(const std::string& status);

    /// The editor's first frame is on screen: the splash goes.
    void close();

private:
    Present present_;
    Close close_;
    std::vector<std::string> shown_;
    std::optional<std::string> status_;
    bool open_ = true;
    std::chrono::steady_clock::time_point clock_;
};

}  // namespace skynet::editor
