#pragma once

// View > Trigger graph: the graph window over the shown level's layer, its
// selection in step with the view's.

#include <memory>
#include <optional>
#include <string>

#include "editor/editor_world.h"
#include "editor/graph_view.h"

namespace retroeng {
struct Vec2;
}
namespace skynet::formats {
class MapFile;
struct MapEntity;
}  // namespace skynet::formats

namespace skynet::editor {

class EditDocument;
class EditorCamera;
class EditorSession;
class GraphView;
class MissionOpener;
class Selection;
class ShownLevel;
class TriggerGraphView;
class TriggerGraphWindow;
struct ChainVerdict;

class TriggerGraphPanel {
public:
    TriggerGraphPanel(EditorSession& session, ShownLevel& shown,
                      Selection& selection, EditorCamera& camera,
                      MissionOpener& opener);

    /// A field's Pick takes the view's click; false: none waits.
    bool pick(int entity);
    /// An Outliner row of the shown level drags onto an entity field.
    void drag_source(const std::string& instance, const formats::MapFile& map,
                     const formats::MapEntity& entity);
    void frame(const retroeng::Vec2& at, float width, float height);
    void ensure_window();

    /// Null until ensure_window() made it.
    TriggerGraphWindow* window() { return graph_window_.get(); }
    /// The window's View-menu tick.
    bool& visible() { return show_graph_; }
    /// The window opened on the selection's node.
    void show_selected();
    /// The document is another one: its graph goes.
    void forget_document();

private:
    /// The shown level's graph; a new view when the document or the shown layer
    /// changed.
    GraphView* view();
    static CanvasChain verdict_row(const ChainVerdict& verdict);

    EditorSession& session_;
    ShownLevel& shown_;
    Selection& selection_;
    EditorCamera& camera_;
    MissionOpener& opener_;
    std::shared_ptr<TriggerGraphWindow> graph_window_;
    std::shared_ptr<TriggerGraphView> graph_view_;
    EditDocument* graph_doc_ = nullptr;
    std::optional<OutlinerItem> graph_focused_;
    bool show_graph_ = false;
};

}  // namespace skynet::editor
