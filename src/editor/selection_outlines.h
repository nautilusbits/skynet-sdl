#pragma once

// The selected entities' outlines in the view: the primary one's, moved with a
// drag or an edit not baked yet, and the Ctrl+clicked ones' in a colour of
// their own.

#include <memory>
#include <vector>

#include "retroeng/core/math.h"

namespace retroeng::editor {
class SelectionOutline;
}

namespace skynet::editor {

class EditorWindow;
class Selection;
class ShownLevel;

class SelectionOutlines {
public:
    SelectionOutlines(ShownLevel& shown, Selection& selection,
                      EditorWindow& window);
    ~SelectionOutlines();

    /// Before the level's mark: a re-bake releases what is made after it.
    void make();
    /// The selected entity's outline, when it is on the shown instance.
    void draw();

private:
    /// The Ctrl+clicked entities' outlines, in a colour of their own.
    void draw_extra();
    /// The outline's triangles moved from where the shown level has the entity
    /// to where the document has it (a drag or an edit not baked); empty: they
    /// stay where they are. `min`/`max` follow them.
    std::vector<retroeng::Vec3> preview(
        int key, const std::vector<retroeng::Vec3>& triangles,
        retroeng::Vec3& min, retroeng::Vec3& max);

    ShownLevel& shown_;
    Selection& selection_;
    EditorWindow& window_;
    std::unique_ptr<retroeng::editor::SelectionOutline> outline_;
    /// The outlines of a multiple selection (the primary has `outline_`).
    std::vector<std::unique_ptr<retroeng::editor::SelectionOutline>>
        extra_outlines_;
    std::vector<retroeng::Vec3> preview_triangles_;
};

}  // namespace skynet::editor
