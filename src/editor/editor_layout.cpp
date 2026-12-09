#include "editor/editor_layout.h"

#include <algorithm>
#include <cstddef>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <system_error>

#include <imgui.h>
#include <imgui_internal.h>

#include "retroeng/core/log.h"
#include "retroeng/core/math.h"
#include "retroeng/editor/imgui_host.h"
#include "editor/editor_options.h"
#include "editor/editor_prefs.h"
#include "editor/editor_window.h"
#include "editor/prefs_file.h"
#include "editor/viewport.h"

namespace skynet::editor {

namespace {

constexpr const char* dock_space_name = "EditorDockSpace";

/// The frame --dock and --float act on (the panels exist by then) and the one
/// they check on.
constexpr int layout_act_frame = 3;
constexpr int layout_check_frame = 6;
constexpr int reset_frame = 8;

/// `path` with its extension ".imgui.ini" (the preferences' layout file).
std::string layout_path_of(const std::string& path) {
    const std::size_t slash = path.find_last_of("/\\");
    const std::size_t dot = path.find_last_of('.');
    const std::size_t start = slash == std::string::npos ? 0 : slash + 1;
    if (dot != std::string::npos && dot >= start) {
        return path.substr(0, dot) + ".imgui.ini";
    }
    return path + ".imgui.ini";
}

}  // namespace

EditorLayout::EditorLayout(const EditorOptions& options, EditorWindow& window,
                           EditorPrefs& prefs, PrefsFile& prefs_file)
    : options_(options),
      window_(window),
      prefs_(prefs),
      prefs_file_(prefs_file) {}

std::optional<std::string> EditorLayout::layout_file(
    const EditorOptions& options,
    const std::optional<std::string>& prefs_path) {
    if (!prefs_path || (options.offscreen && !options.prefs)) {
        return std::nullopt;
    }
    return layout_path_of(*prefs_path);
}

void EditorLayout::panel_at(const retroeng::Vec2& at,
                            const retroeng::Vec2& size) {
    const ImGuiCond cond = window_.imgui()->layout_reset()
                               ? ImGuiCond_Always
                               : ImGuiCond_FirstUseEver;
    const ImGuiViewport* main = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(ImVec2(main->Pos.x + at.x, main->Pos.y + at.y),
                            cond);
    ImGui::SetNextWindowSize(ImVec2(size.x, size.y), cond);
    if (window_.imgui()->layout_reset()) {
        ImGui::SetNextWindowViewport(main->ID);
    }
}

bool EditorLayout::begin_panel(EditorPanel panel) {
    bool open = true;
    const bool shown = ImGui::Begin(EditorPanels::title(panel), &open);
    if (!open) {
        EditorPanels::hide(prefs_, panel);
        prefs_file_.mark();
    }
    return shown;
}

std::uint32_t EditorLayout::central_node() {
    const ImGuiDockNode* node = ImGui::DockBuilderGetCentralNode(dock_space_);
    return node != nullptr ? node->ID : dock_space_;
}

void EditorLayout::dock_space(float top, float bottom, bool keep_alive) {
    const ImGuiViewport* main = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(ImVec2(main->Pos.x, main->Pos.y + top));
    ImGui::SetNextWindowSize(
        ImVec2(std::max(main->Size.x, 1.0f),
               std::max(main->Size.y - top - bottom, 1.0f)));
    ImGui::SetNextWindowViewport(main->ID);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGuiWindowFlags flags =
        ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoCollapse |
        ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
        ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoBringToFrontOnFocus |
        ImGuiWindowFlags_NoNavFocus | ImGuiWindowFlags_NoBackground |
        ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollbar;
    // Kept alive under a preview it takes no input: hovered, ImGui would want
    // the mouse and swallow its motion, the preview's mouse look.
    if (keep_alive) {
        flags |= ImGuiWindowFlags_NoInputs;
    }
    ImGui::Begin("##dockhost", nullptr, flags);
    ImGui::PopStyleVar(3);
    dock_space_ = ImGui::GetID(dock_space_name);
    // Passthru fills the dock space with the window colour once the Viewport is
    // in its middle: none (the window's clear colour shows); docked panels fill
    // their own.
    ImGui::PushStyleColor(ImGuiCol_WindowBg, 0u);
    ImGui::DockSpace(dock_space_, ImVec2(0.0f, 0.0f),
                     keep_alive ? ImGuiDockNodeFlags_KeepAliveOnly
                                : ImGuiDockNodeFlags_PassthruCentralNode);
    ImGui::PopStyleColor();
    ImGui::End();
}

void EditorLayout::act() {
    ++layout_frame_;
    if (default_layout_due_ != 0 && layout_frame_ >= default_layout_due_) {
        default_layout_due_ = 0;
        dock_default_layout();
    }

    if (layout_frame_ == layout_act_frame) {
        if (options_.dock && !options_.dock->empty()) {
            ImGuiID left = 0;
            ImGuiID rest = 0;
            ImGui::DockBuilderSplitNode(dock_space_, ImGuiDir_Left, 0.25f,
                                        &left, &rest);
            for (const std::string& name : *options_.dock) {
                ImGui::DockBuilderDockWindow(name.c_str(), left);
            }
            ImGui::DockBuilderFinish(dock_space_);
        }

        // A docked panel (the Viewport) leaves its node first; it moves the
        // frame after.
        if (options_.float_panel) {
            ImGuiWindow* window =
                ImGui::FindWindowByName(options_.float_panel->c_str());
            if (window != nullptr && window->DockNode != nullptr) {
                ImGui::DockContextQueueUndockWindow(ImGui::GetCurrentContext(),
                                                    window);
            }
        }
    }

    if (layout_frame_ == layout_act_frame + 1 && options_.float_panel) {
        // Beside the main window, off it: a window of its own.
        const ImGuiViewport* main = ImGui::GetMainViewport();
        ImGui::SetWindowPos(
            options_.float_panel->c_str(),
            ImVec2(main->Pos.x + main->Size.x + 40.0f, main->Pos.y + 40.0f));
    }

    if (layout_frame_ == layout_check_frame) {
        layout_checked_ = true;
        check_layout();
    }

    if (layout_frame_ == reset_frame && options_.reset_layout) {
        reset();
    }
}

void EditorLayout::reset() {
    if (!window_.imgui()) {
        return;
    }
    window_.imgui()->reset_layout();
    // ImGui clears the saved layout in its next frame; the panels are docked
    // again a frame after that (unless --dock/--float choose their own).
    if (!options_.dock && !options_.float_panel) {
        default_layout_due_ = layout_frame_ + 2;
    }
    const EditorPrefs defaults;
    prefs_.show_outliner = defaults.show_outliner;
    prefs_.show_properties = defaults.show_properties;
    prefs_.show_log = defaults.show_log;
    prefs_.show_place = defaults.show_place;
    prefs_.show_mission = defaults.show_mission;
    prefs_.show_validation = defaults.show_validation;
    prefs_.show_assets = defaults.show_assets;
    prefs_file_.mark();
    retroeng::Log::info("Edit", "Layout reset");
}

bool EditorLayout::failed() const {
    if ((options_.dock || options_.float_panel) && !layout_checked_) {
        retroeng::Log::error(
            "Edit", std::string("--dock/--float: the run ended before frame ") +
                        std::to_string(layout_check_frame) + " (their check)");
        return true;
    }
    return layout_failed_;
}

void EditorLayout::dock_default_layout() {
    // Log across the bottom, the outliner over the place panel down the left,
    // the details the whole right (its Trigger section in reach without
    // scrolling), the Viewport in the middle: the scene is drawn only where
    // the Viewport is, not under the panels.
    ImGuiID log = 0;
    ImGuiID rest = 0;
    ImGui::DockBuilderSplitNode(dock_space_, ImGuiDir_Down, 0.22f, &log, &rest);

    ImGuiID left = 0;
    ImGuiID middle = 0;
    ImGui::DockBuilderSplitNode(rest, ImGuiDir_Left, 0.22f, &left, &middle);

    ImGuiID outliner = 0;
    ImGuiID place = 0;
    ImGui::DockBuilderSplitNode(left, ImGuiDir_Down, 0.5f, &place, &outliner);

    ImGuiID details = 0;
    ImGuiID centre = 0;
    ImGui::DockBuilderSplitNode(middle, ImGuiDir_Right, 0.28f, &details,
                                &centre);

    ImGui::DockBuilderDockWindow("Log", log);
    ImGui::DockBuilderDockWindow("Outliner", outliner);
    ImGui::DockBuilderDockWindow("Details", details);
    ImGui::DockBuilderDockWindow("Place", place);
    ImGui::DockBuilderDockWindow(Viewport::title, centre);
    ImGui::DockBuilderFinish(dock_space_);
    retroeng::Log::info("Edit",
                        "Default layout: panels docked round the Viewport");
}

void EditorLayout::check_layout() {
    if (options_.dock) {
        for (const std::string& name : *options_.dock) {
            ImGuiWindow* window = ImGui::FindWindowByName(name.c_str());
            ImGuiDockNode* root =
                window == nullptr ? nullptr : window->DockNode;
            while (root != nullptr && root->ParentNode != nullptr) {
                root = root->ParentNode;
            }
            if (root == nullptr || root->ID != dock_space_) {
                retroeng::Log::error(
                    "Edit", "--dock: " + name +
                                " is not docked in the main dock space");
                layout_failed_ = true;
            } else {
                char line[160];
                std::snprintf(
                    line, sizeof(line),
                    "--dock: %s docked in the main dock space (node 0x%08X)",
                    name.c_str(), window->DockNode->ID);
                retroeng::Log::info("Edit", line);
            }
        }
    }

    if (options_.float_panel) {
        const std::string& name = *options_.float_panel;
        ImGuiWindow* window = ImGui::FindWindowByName(name.c_str());
        const ImGuiViewport* main = ImGui::GetMainViewport();
        if (window == nullptr || window->Viewport == nullptr ||
            window->ViewportId == main->ID ||
            window_.imgui()->viewport_windows() == 0 ||
            window_.renderer()->ui_window_count() == 0) {
            retroeng::Log::error(
                "Edit",
                "--float: " + name + " has no window of its own (" +
                    std::to_string(window_.imgui()->viewport_windows()) +
                    " panel windows, " +
                    std::to_string(window_.renderer()->ui_window_count()) +
                    " claimed)");
            layout_failed_ = true;
        } else {
            retroeng::Log::info(
                "Edit",
                "--float: " + name + " in a window of its own (" +
                    std::to_string(window_.imgui()->viewport_windows()) +
                    " panel windows, " +
                    std::to_string(window_.renderer()->ui_window_count()) +
                    " claimed by the renderer)");
        }
    }
}

std::string EditorLayout::migrate(const std::string& ini) {
    // Drops each removed window's section; its dock node, holding no window
    // then, is pruned by ImGui when it loads the file.
    std::string out;
    out.reserve(ini.size());
    bool dropping = false;
    std::istringstream lines(ini);
    std::string line;
    while (std::getline(lines, line)) {
        if (!line.empty() && line.front() == '[') {
            dropping = std::find(removed_windows.begin(), removed_windows.end(),
                                 line) != removed_windows.end();
        }
        if (dropping) {
            continue;
        }
        out += line;
        out += '\n';
    }
    return out;
}

void EditorLayout::migrate_file(const std::string& file) {
    std::error_code error;
    const std::filesystem::path path = std::filesystem::u8path(file);
    if (!std::filesystem::exists(path, error)) {
        return;
    }

    std::string ini;
    {
        std::ifstream in(path, std::ios::binary);
        std::ostringstream text;
        text << in.rdbuf();
        ini = text.str();
    }
    const std::string migrated = migrate(ini);
    if (migrated == ini) {
        return;
    }

    // Written beside it, then renamed over it: a failed write keeps the old.
    const std::filesystem::path temp = std::filesystem::u8path(file + ".tmp");
    {
        std::ofstream out(temp, std::ios::binary | std::ios::trunc);
        out << migrated;
        out.close();
        if (!out) {
            retroeng::Log::warn("Edit", "Layout not migrated: " + file);
            std::filesystem::remove(temp, error);
            return;
        }
    }
    std::filesystem::rename(temp, path, error);
    if (error) {
        retroeng::Log::warn("Edit", "Layout not migrated: " + error.message());
        return;
    }
    retroeng::Log::info("Edit", "Layout: removed panels dropped");
}

void EditorLayout::start(const std::optional<std::string>& file) {
    // No layout saved yet: the panels are docked round the Viewport instead of
    // floating over a whole-window one (--dock/--float choose their own).
    std::error_code ignored;
    if (!options_.dock && !options_.float_panel &&
        (!file || !std::filesystem::exists(*file, ignored))) {
        default_layout_due_ = layout_act_frame;
    }
    if (file) {
        migrate_file(*file);
    }
    window_.imgui()->set_layout_path(file);
}

bool EditorLayout::acted() const {
    return layout_frame_ > layout_act_frame;
}

}  // namespace skynet::editor
