#pragma once

// The panels' layout (Port of SkyNet.Edit/EditorApp.Layout.cs): a dock space
// over the main window between the menu bar and the status bar (the Viewport
// window, the 3D view, docked in its middle), panels placed by default where
// they always were, View > Reset layout. ImGui keeps the panel layout itself
// (its layout file).

#include <array>
#include <cstdint>
#include <optional>
#include <string>

#include "editor/editor_panels.h"

namespace retroeng {
struct Vec2;
}

namespace skynet::editor {

class EditorPrefs;
class EditorWindow;
class PrefsFile;
struct EditorOptions;

class EditorLayout {
public:
    EditorLayout(const EditorOptions& options, EditorWindow& window,
                 EditorPrefs& prefs, PrefsFile& prefs_file);

    /// The layout file beside the preferences; none for a batch run, nor for an
    /// offscreen one without its own --prefs (it never touches the user's
    /// layout).
    static std::optional<std::string> layout_file(
        const EditorOptions& options,
        const std::optional<std::string>& prefs_path);
    /// A panel's default place (from the main window's top-left) and size: its
    /// first time, or again after View > Reset layout.
    void panel_at(const retroeng::Vec2& at, const retroeng::Vec2& size);
    /// A View-menu panel's window with its X: closing it clears the menu's
    /// tick.
    bool begin_panel(EditorPanel panel);
    /// The dock space's central node (the dock space itself while it has
    /// none).
    std::uint32_t central_node();
    /// The dock space over the main window from top to bottom above its foot;
    /// keep_alive: only kept (the preview shows no panels).
    void dock_space(float top, float bottom, bool keep_alive = false);
    /// --dock, --float and --reset-layout, after the panels of a frame.
    void act();
    /// View > Reset layout: the panels back where they start, undocked, in the
    /// main window, the default ones shown; the Viewport docked in the middle
    /// again.
    void reset();
    /// Whether --dock or --float failed, or the run ended before their check.
    bool failed() const;

    /// The windows of panels gone from the editor, by their layout section
    /// (the Triggers panel is Details' Trigger section now).
    static constexpr std::array<const char*, 1> removed_windows{
        "[Window][Triggers]"};
    /// A layout file's text without the removed windows' sections: an old
    /// layout loads as if they had never been there.
    static std::string migrate(const std::string& ini);

    /// The layout kept in `file` (none: no layout is kept), migrated first.
    void start(const std::optional<std::string>& file);
    /// --dock and --float have acted.
    bool acted() const;

private:
    /// The first start's layout: the panels docked round the Viewport (the
    /// scene is drawn only in the Viewport, not under them).
    void dock_default_layout();
    void check_layout();
    /// The layout file migrated in place (migrate()), written atomically.
    void migrate_file(const std::string& file);

    const EditorOptions& options_;
    EditorWindow& window_;
    EditorPrefs& prefs_;
    PrefsFile& prefs_file_;
    std::uint32_t dock_space_ = 0;
    int layout_frame_ = 0;
    /// The frame the docked default layout is applied on (0: never).
    int default_layout_due_ = 0;
    bool layout_checked_ = false;
    bool layout_failed_ = false;
};

}  // namespace skynet::editor
