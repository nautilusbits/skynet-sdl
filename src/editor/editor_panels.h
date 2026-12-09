#pragma once

// Port of SkyNet.Edit/EditorPanels.cs: each docked panel's View-menu tick in
// the preferences. The panel's tab has an X; closing it clears the tick, and
// View brings the panel back.

namespace skynet::editor {

class EditorPrefs;

enum class EditorPanel {
    Outliner,
    Details,
    Place,
    Mission,
    Validation,
    Log,
};

class EditorPanels {
public:
    /// The panel's window title ("Outliner"): its ImGui id and its tab.
    static const char* title(EditorPanel panel);

    /// Whether the panel's View-menu tick is set.
    static bool shown(const EditorPrefs& p, EditorPanel panel);

    /// The panel closed: its tick cleared.
    static void hide(EditorPrefs& p, EditorPanel panel);
};

}  // namespace skynet::editor
