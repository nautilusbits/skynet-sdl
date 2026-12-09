#include "editor/editor_panels.h"

#include "editor/editor_prefs.h"

namespace skynet::editor {
namespace {

/// The preference that holds the panel's tick (const or not, as `p`).
template <typename Prefs>
auto& tick(Prefs& p, EditorPanel panel) {
    switch (panel) {
        case EditorPanel::Outliner:
            return p.show_outliner;
        case EditorPanel::Details:
            return p.show_properties;
        case EditorPanel::Place:
            return p.show_place;
        case EditorPanel::Mission:
            return p.show_mission;
        case EditorPanel::Validation:
            return p.show_validation;
        case EditorPanel::Log:
        default:
            return p.show_log;
    }
}

}  // namespace

const char* EditorPanels::title(EditorPanel panel) {
    switch (panel) {
        case EditorPanel::Outliner:
            return "Outliner";
        case EditorPanel::Details:
            return "Details";
        case EditorPanel::Place:
            return "Place";
        case EditorPanel::Mission:
            return "Mission";
        case EditorPanel::Validation:
            return "Validation";
        case EditorPanel::Log:
        default:
            return "Log";
    }
}

bool EditorPanels::shown(const EditorPrefs& p, EditorPanel panel) {
    return tick(p, panel);
}

void EditorPanels::hide(EditorPrefs& p, EditorPanel panel) {
    tick(p, panel) = false;
}

}  // namespace skynet::editor
