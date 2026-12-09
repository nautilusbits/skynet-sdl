#pragma once

// The start-up splash's end (Port of SkyNet.Edit/EditorApp.Splash.cs). The
// splash is a window of its own (SplashScreen, made in main); the main window
// opens hidden and is shown with its first frames, the splash closed after it.

#include <memory>
#include <string>

namespace skynet::editor {

class EditorWindow;
class SplashScreen;
struct EditorOptions;

/// Whether the Viewport has a scene for the frame that may show the window.
enum class ViewReady { No, Yes };

class WindowReveal {
public:
    /// `splash`: null when this run shows none.
    WindowReveal(const EditorOptions& options, EditorWindow& window,
                 std::unique_ptr<SplashScreen> splash);
    ~WindowReveal();

    /// A start-up stage on the splash's status line.
    void step(const std::string& status);

    /// Before a present: the hidden main window shown once (a present before
    /// it is dropped), after dropped_frames, or while not `ready` (no scene in
    /// the Viewport) up to reveal_latest.
    void show(ViewReady ready);

    /// After a present: the splash closed once the window is shown.
    void close_splash();

private:
    const EditorOptions& options_;
    EditorWindow& window_;
    std::unique_ptr<SplashScreen> splash_;
    /// The hidden main window shown and the frames presented before it
    /// (dropped).
    bool window_shown_ = false;
    int hidden_frames_ = 0;
};

}  // namespace skynet::editor
