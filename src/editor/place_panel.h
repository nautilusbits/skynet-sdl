#pragma once

// The Place panel (editor plan step E7, Port of
// SkyNet.Edit/EditorApp.Place.cs): palettes of props, robots, pickups, markers
// and lights; an armed item is put down where the next click in the view meets
// the level (floor and grid snap honoured), one add command each. Del deletes
// the selected entity, Ctrl+D duplicates it.
//
// Each palette is a table: the item's name and what it is (the user's note,
// else the built-in description: PlaceInfo); a row's tooltip shows its
// picture, hp and act; its right-click menu shows it in the Assets panel,
// edits its note, finds it in the Outliner or puts it where the camera looks.
//
// The palette reads the document's edited layer, not the level's baked map: an
// add shows at once, the level catching up after the rebuild pause.

#include <optional>
#include <string>

#include "editor/place_info.h"
#include "editor/place_list.h"
#include "editor/place_palette.h"

namespace retroeng {
struct Vec2;
}  // namespace retroeng

namespace skynet::editor {

class EditorAssets;
class EditorLayout;
class EditorPrefs;
class EditorSession;
class OutlinerPanel;
class PlaceDrag;
class Selection;
class SelectionEdits;
class ShownLevel;
class ViewPicker;
class Viewport;
struct ViewClick;

class PlacePanel {
public:
    PlacePanel(EditorSession& session, ShownLevel& shown, Selection& selection,
               EditorLayout& layout, ViewPicker& picker, Viewport& viewport,
               ViewClick& click, SelectionEdits& edits, PlaceDrag& place_drag,
               const EditorPrefs& prefs, EditorAssets& assets,
               OutlinerPanel& outliner,
               const std::optional<std::string>& prefs_path);

    void draw(const retroeng::Vec2& at, const retroeng::Vec2& size);
    /// --place kind:text: the first item of that palette whose label holds the
    /// text, armed.
    bool arm(const std::string& name);
    /// The armed item put down where a pixel's ray first meets an entity or the
    /// ground, onto the floor under that point when floor snap is on and on the
    /// grid when grid snap is; null: nothing there.
    std::optional<int> place_at(float x, float y, float width, float height);
    /// Del and Esc, when the view has the keys.
    void keys();
    /// The Place panel's tab, when the preferences say one is open.
    void tab_from_prefs();

    /// The open tab.
    PlaceKind kind() const;

private:
    /// The palettes' tabs, the filter, the list (click arms, drag places),
    /// Delete and Duplicate.
    void tabs();
    /// The open palette's table: name, description; a click arms, a drag
    /// places, a double click edits the note.
    void table(float height);
    /// A row's tooltip: its picture, label, hp and act, what it is.
    void row_tip(const PlaceItem& item);
    /// A row's right-click menu.
    void row_menu(const PlaceItem& item);
    /// The note editor, open on `note_item_`.
    void note_popup();
    /// The item's hp / act line ("hp 50  act: slide X +64  (0x3F)"); empty:
    /// none.
    std::string stats(const PlaceItem& item) const;

    EditorSession& session_;
    ShownLevel& shown_;
    Selection& selection_;
    EditorLayout& layout_;
    Viewport& viewport_;
    ViewClick& click_;
    SelectionEdits& edits_;
    PlaceDrag& place_drag_;
    const EditorPrefs& prefs_;
    /// The palette asked for (--place, the preferences) is the tab to select.
    bool place_tab_forced_ = false;
    PlaceList list_;
    EditorAssets& assets_;
    OutlinerPanel& outliner_;
    /// The descriptions and the user's notes.
    PlaceInfo info_;
    /// The item whose note is edited, the text being edited, and whether
    /// the editor is to open this frame.
    std::optional<PlaceItem> note_item_;
    std::string note_text_;
    bool note_open_ = false;
    /// The last save of the note failed: the editor stays open saying so.
    bool note_failed_ = false;
};

}  // namespace skynet::editor
