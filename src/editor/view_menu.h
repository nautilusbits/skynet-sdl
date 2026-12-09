#pragma once

// The View menu: the look, the panels, what the view draws, the snapping, the
// camera and the instances.

namespace skynet::editor {

class DetailsPanel;
class EditorAssets;
class EditorCamera;
class EditorEffects;
class EditorLayout;
class EditorPrefs;
class EditorSession;
class EditorTables;
class EditorWindow;
class LinkLines;
class MarkerBoxes;
class MissionOpener;
class PrefsFile;
class Selection;
class ShownLevel;
class TransformTool;
class TriggerGraphPanel;
struct ViewChoices;

/// What the View menu acts on.
struct ViewMenuParts {
    EditorSession& session;
    ShownLevel& shown;
    Selection& selection;
    EditorCamera& camera;
    EditorWindow& window;
    ViewChoices& view;
    EditorPrefs& prefs;
    PrefsFile& prefs_file;
    MissionOpener& opener;
    EditorLayout& layout;
    EditorAssets& assets;
    EditorTables& tables;
    EditorEffects& effects;
    TriggerGraphPanel& graph;
    DetailsPanel& details;
    TransformTool& transform;
    MarkerBoxes& markers;
    LinkLines& links;
};

class ViewMenu {
public:
    explicit ViewMenu(const ViewMenuParts& parts);

    /// The view menu (Look, panels, visibility, camera).
    void draw();

private:
    const ViewMenuParts parts_;
};

}  // namespace skynet::editor
