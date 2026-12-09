#pragma once

// The editor's window: its SDL window, the GPU's renderer, ImGui's host and the
// folder dialogs. Declared before everything that holds GPU resources, so it
// goes last.

#include <functional>
#include <memory>

#include "retroeng/platform/file_dialogs.h"

namespace retroeng::editor {
class ImGuiHost;
class WindowTracker;
}  // namespace retroeng::editor
namespace retroeng::platform {
class Window;
}
namespace retroeng::render {
class Renderer;
}

namespace skynet::editor {

struct EditorOptions;
class EditorPrefs;

class EditorWindow {
public:
    EditorWindow();
    ~EditorWindow();

    EditorWindow(const EditorWindow&) = delete;
    EditorWindow& operator=(const EditorWindow&) = delete;

    /// The window (hidden until WindowReveal shows it) where it was last time
    /// and the renderer; false (logged) when one does not start.
    bool open(const EditorOptions& options, const EditorPrefs& prefs);

    /// ImGui's host over the window.
    void start_imgui(const EditorOptions& options);

    /// Null until open() made it.
    retroeng::platform::Window* window() const { return window_.get(); }
    retroeng::render::Renderer* renderer() const { return renderer_.get(); }
    retroeng::editor::WindowTracker* tracker() const { return tracker_.get(); }
    /// Null until start_imgui() made it.
    retroeng::editor::ImGuiHost* imgui() const { return imgui_.get(); }

    /// The folder dialogs (Preferences, Save As).
    retroeng::platform::FileDialogs& dialogs() { return dialogs_; }

private:
    /// The main window where it was last time (a shown window only).
    void restore(const EditorOptions& options, const EditorPrefs& prefs);

    std::unique_ptr<retroeng::platform::Window> window_;
    std::unique_ptr<retroeng::render::Renderer> renderer_;
    std::unique_ptr<retroeng::editor::ImGuiHost> imgui_;
    std::unique_ptr<retroeng::editor::WindowTracker> tracker_;
    retroeng::platform::FileDialogs dialogs_;
};

}  // namespace skynet::editor
