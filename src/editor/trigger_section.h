#pragma once

// The trigger tools in Details' Trigger section (once the Triggers panel,
// Port of SkyNet.Edit/EditorApp.Triggers.cs): the selected record's Pick in
// view and Unlink, the chain it starts and its exit. Details' rows hold the
// act, next, flags and wreck; every change is one undo step of the document,
// written by File > Save (TriggerFields drawn in ImGui).
//
//   Details > Trigger   act, next, flags... (rows)
//                       [Pick in view] [Unlink]
//                       Chain: 3 records  (list)
//                       Exit / Connect exit

#include <string>

#include "editor/trigger_fields.h"

namespace skynet::editor {

class EditorSession;
class Selection;
class ShownLevel;
class TransformTool;
struct ViewClick;

class TriggerSection {
public:
    TriggerSection(EditorSession& session, ShownLevel& shown,
                   Selection& selection, ViewClick& click,
                   TransformTool& transform);

    /// The tools of the selected record, inside Details' Trigger section.
    void draw();
    void set_next(const std::string& layer, int key, int next);
    /// The selected record is an exit with a mission link: the link, not the
    /// record's own map and arrival rows, says where it leads.
    bool linked_exit() const;

private:
    void link_tools(const TriggerSubject& s);
    void chain_list(const TriggerSubject& s);
    void exit_fields(const TriggerSubject& s);

    TriggerFields fields_;
};

}  // namespace skynet::editor
