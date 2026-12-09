#pragma once

// The Validation panel (Port of SkyNet.Edit/EditorApp.Validation.cs): the
// validator's rows over the open document, checked again once its edits paused
// (ValidationList drawn in ImGui).

#include "editor/validation_list.h"

namespace retroeng {
struct Vec2;
}

namespace skynet::editor {

class EditorLayout;
class EditorSession;
class MissionOpener;
class Selection;
class ShownLevel;

class ValidationPanel {
public:
    ValidationPanel(EditorSession& session, ShownLevel& shown,
                    Selection& selection, MissionOpener& opener,
                    EditorLayout& layout);

    void draw(const retroeng::Vec2& at, const retroeng::Vec2& size);

private:
    void rows();

    ValidationList list_;
    EditorLayout& layout_;
};

}  // namespace skynet::editor
