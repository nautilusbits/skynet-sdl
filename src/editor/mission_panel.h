#pragma once

// The Mission panel: the mission's instances, groups, start and game
// properties, each change one undo step of the document (MissionForm drawn in
// ImGui).

#include <string>

#include "editor/mission_form.h"

namespace retroeng {
struct Vec2;
}

namespace skynet::editor {

class EditorLayout;
class EditorSession;
class MissionOpener;
class Selection;
class ShownLevel;

class MissionPanel {
public:
    MissionPanel(EditorSession& session, ShownLevel& shown,
                 Selection& selection, MissionOpener& opener,
                 EditorLayout& layout);

    void draw(const retroeng::Vec2& at, const retroeng::Vec2& size);

private:
    void fields();

    MissionForm form_;
    EditorLayout& layout_;
    std::string new_instance_id_;
    int new_instance_map_ = 210;
};

}  // namespace skynet::editor
