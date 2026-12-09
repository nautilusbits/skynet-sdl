#pragma once

// The selection's edits as Unreal has them (kept simple): Delete, Duplicate
// (Ctrl+D), Copy / Cut / Paste (Ctrl+C / X / V, Ctrl+Shift+V in place) through
// EntityClipboard (kept across maps and missions), Drop to floor (End), and
// snap / align / distribute (EntityArrange). Each one undo step; the shown
// level is baked again from the layer (Port of
// SkyNet.Edit/EditorApp.Arrange.cs).

#include <optional>

#include "editor/entity_arrange.h"
#include "editor/entity_clipboard.h"

namespace skynet::editor {

class EditorPrefs;
class EditorSession;
class Selection;
class ShownLevel;
class ViewPicker;
class Viewport;

class SelectionEdits {
public:
    SelectionEdits(EditorSession& session, ShownLevel& shown,
                   Selection& selection, ViewPicker& picker, Viewport& viewport,
                   const EditorPrefs& prefs);

    void remove();
    /// Copies of the selection PlacePalette::duplicate_offset beside it,
    /// selected.
    void duplicate();
    /// The selection put down onto the floor under each one's feet (one step).
    void drop_to_floor();
    /// The Edit menu's clipboard and Arrange items.
    void menu_items(bool selected);
    /// Ctrl+C / X / V, Ctrl+Shift+V, when ImGui does not hold the keyboard.
    void keys();

private:
    /// Edit > Arrange's items, over `ArrangeAxis`.
    enum class ArrangeAction {
        DropToFloor,
        SnapToGrid,
        AlignMin,
        AlignCentre,
        AlignMax,
        Distribute
    };

    /// Where Edit > Paste puts the clipboard: under the pointer, or where the
    /// copies came from.
    enum class PasteAt { Cursor, Same };

    void copy_selection();
    void cut_selection();
    /// The clipboard added to the shown level, at the ground under the pointer
    /// (none there: where they were) or where they were; the copies selected.
    void paste(PasteAt where);
    void arrange(ArrangeAction action, ArrangeAxis axis);

    EditorSession& session_;
    ShownLevel& shown_;
    Selection& selection_;
    ViewPicker& picker_;
    Viewport& viewport_;
    const EditorPrefs& prefs_;
    /// Edit > Copy's entities.
    std::optional<EntityClipboard> clipboard_;
};

}  // namespace skynet::editor
