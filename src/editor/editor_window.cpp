#include "editor/editor_window.h"

#include <exception>
#include <string>

#include "retroeng/core/log.h"
#include "retroeng/editor/imgui_host.h"
#include "retroeng/editor/window_tracker.h"
#include "retroeng/platform/window.h"
#include "retroeng/render/renderer.h"
#include "editor/editor_options.h"
#include "editor/editor_prefs.h"

namespace skynet::editor {

using retroeng::render::Resolution;

EditorWindow::EditorWindow() = default;
EditorWindow::~EditorWindow() = default;

bool EditorWindow::open(const EditorOptions& options,
                        const EditorPrefs& prefs) {
    window_ = std::make_unique<retroeng::platform::Window>();
    retroeng::platform::WindowOptions window_options;
    window_options.visibility = options.offscreen
                                    ? retroeng::platform::Visibility::Hidden
                                    : retroeng::platform::Visibility::Deferred;
    window_options.resizable = true;
    if (!window_->create("SkyNET mission editor", options.width, options.height,
                         window_options)) {
        retroeng::Log::error(
            "Edit", std::string("The window does not open: ") + SDL_GetError());
        return false;
    }

    tracker_ = std::make_unique<retroeng::editor::WindowTracker>(*window_);
    restore(options, prefs);

    try {
        renderer_ =
            std::make_unique<retroeng::render::Renderer>(*window_, options.gpu);
    } catch (const std::exception& e) {
        retroeng::Log::error(
            "Edit", std::string("The renderer does not start: ") + e.what());
        return false;
    }

    renderer_->set_hidden_size(Resolution{options.width, options.height});
    // .3D faces wind counter-clockwise seen from their visible side; DOS culls
    // the back.
    renderer_->set_front_face(retroeng::render::Winding::CounterClockwise);
    return true;
}

void EditorWindow::start_imgui(const EditorOptions& options) {
    // Offscreen nothing may show: a panel past the hidden window's edge would
    // otherwise get an OS window of its own (ImGui's multi-viewports).
    imgui_ = std::make_unique<retroeng::editor::ImGuiHost>(
        *window_, *renderer_, !options.offscreen);
    imgui_->show_demo = options.imgui_demo;
    imgui_->panel_title = "SkyNET panel";
}

void EditorWindow::restore(const EditorOptions& options,
                           const EditorPrefs& prefs) {
    if (options.offscreen || !prefs.window) {
        return;
    }
    const retroeng::editor::WindowState saved = *prefs.window;
    const retroeng::editor::WindowState placed = tracker_->apply(saved);
    const bool moved = placed.x != saved.x || placed.y != saved.y ||
                       placed.width != saved.width ||
                       placed.height != saved.height ||
                       placed.display != saved.display;
    if (moved) {
        retroeng::Log::info(
            "Edit",
            "The window's last place is off the displays there are now: it "
            "opens on " +
                placed.display.value_or("the main display"));
    }
}

}  // namespace skynet::editor
