#pragma once

// A click in the view: it selects the nearest entity under the pointer, puts
// the armed Place item down, or answers a Pick (a link's next, a trigger graph
// field).

#include <optional>

namespace skynet::editor {

class EditorCamera;
class EditorLayout;
class LevelTerrain;
class PlacePanel;
class Selection;
class ShownLevel;
class TransformTool;
class TriggerGraphPanel;
class TriggerSection;
class Viewport;
struct EditorOptions;
struct ViewClick;

class ViewClicks {
public:
    ViewClicks(const EditorOptions& options, ShownLevel& shown,
               Selection& selection, EditorCamera& camera, Viewport& viewport,
               EditorLayout& layout, LevelTerrain& terrain,
               TriggerGraphPanel& graph, TriggerSection& triggers,
               PlacePanel& place, TransformTool& transform, ViewClick& click);

    /// A left click in the view selects the nearest entity under the pointer.
    void click();
    /// --click, once the Viewport has its size after --dock and --float: a
    /// pick (or the armed item placed) at that pixel of the view; false when
    /// the armed item finds nothing there.
    bool scripted();

private:
    /// Selects the nearest entity of the shown instance under a pixel of a
    /// width x height view (nothing hit: the selection stays).
    std::optional<int> pick_at(float x, float y, float width, float height);

    const EditorOptions& options_;
    ShownLevel& shown_;
    Selection& selection_;
    EditorCamera& camera_;
    Viewport& viewport_;
    EditorLayout& layout_;
    LevelTerrain& terrain_;
    TriggerGraphPanel& graph_;
    TriggerSection& triggers_;
    PlacePanel& place_;
    TransformTool& transform_;
    ViewClick& click_;
    /// --click ran (it waits for the Viewport window's size).
    bool click_done_ = false;
};

}  // namespace skynet::editor
