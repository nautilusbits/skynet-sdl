#pragma once

// The Outliner (Port of SkyNet.Edit/EditorApp.Outliner.cs): the mission's
// instances and their entities by kind, the search box and the kind chips, an
// eye and a lock on each row.

#include <string>
#include <vector>

#include "editor/outliner_filter.h"
#include "formats/map_file.h"

namespace retroeng {
struct Vec2;
}

namespace skynet::editor {

class EditorLayout;
class EditorSession;
class MissionOpener;
class Selection;
class ShownLevel;
class TriggerGraphPanel;

class OutlinerPanel {
public:
    OutlinerPanel(EditorSession& session, ShownLevel& shown,
                  Selection& selection, MissionOpener& opener,
                  EditorLayout& layout, TriggerGraphPanel& graph);

    void draw(const retroeng::Vec2& at, const retroeng::Vec2& size);
    /// The search box set to `text` (the Place panel's Find on this map).
    void find(const std::string& text);

private:
    /// The search box, the kind chips, the shown level's count and "Select all
    /// matching".
    void filter_bar(float width);
    /// Selects the `entities` of `instance` the outliner's filter matches (the
    /// first primary), the hidden and locked ones left out: the count.
    int select_all(const std::string& instance, const std::string& layer,
                   const std::vector<formats::MapEntity>& entities);

    EditorSession& session_;
    ShownLevel& shown_;
    Selection& selection_;
    MissionOpener& opener_;
    EditorLayout& layout_;
    TriggerGraphPanel& graph_;
    /// The outliner's search and kind chips, and its text box.
    OutlinerFilter outliner_filter_;
    std::string outliner_text_;
    /// The search or chips changed: the shown instance's groups open once.
    bool outliner_open_ = false;
};

}  // namespace skynet::editor
