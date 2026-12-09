#pragma once

// The Place panel's model, without ImGui: the open palette (kind), its filter,
// the armed item (ViewClick::armed), the palette of the shown layer (cached
// until the layer's edits or the kind change), and putting an item down.
//
//   PlacePanel (ImGui) --> PlaceList --> PlacePalette over the edited layer

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

#include "editor/place_palette.h"

namespace retroeng {
struct Vec3;
}

namespace skynet::editor {

class PlaceInfo;

/// What --place found: no such palette, its palette but no item, an item.
enum class PlaceArm { NoPalette, NoMatch, Armed };

class EditorSession;
class Selection;
class ShownLevel;
class ViewPicker;
struct ViewClick;

class PlaceList {
public:
    /// The palettes, in the order their tabs open.
    static constexpr PlaceKind kinds[] = {PlaceKind::Prop,   PlaceKind::Robot,
                                          PlaceKind::Pickup, PlaceKind::Marker,
                                          PlaceKind::Light,  PlaceKind::Sprite};

    /// A kind's tab name ("Props", "Robots", ...).
    static const char* tab_name(PlaceKind kind);

    PlaceList(EditorSession& session, ShownLevel& shown, Selection& selection,
              ViewPicker& picker, ViewClick& click);

    PlaceKind kind() const { return kind_; }
    /// Another palette: the armed item let go.
    void set_kind(PlaceKind kind);

    const std::string& filter() const { return filter_; }
    void set_filter(const std::string& text) { filter_ = text; }

    /// The open palette's items the filter lets through: in the label, or in
    /// `info`'s description or note of the item.
    std::vector<const PlaceItem*> shown_items(const PlaceInfo& info);
    bool armed(const PlaceItem& item) const;
    /// A click on an item: armed, or let go when it was.
    void toggle(const PlaceItem& item);
    /// What to do next: "Click in the view to place X (Esc stops)." or how to
    /// start.
    std::string hint() const;
    /// The armed item's label, trimmed; empty: none.
    std::string armed_label() const;

    /// --place kind:text: the first item of that palette whose label holds the
    /// text, armed.
    PlaceArm arm(const std::string& spec);
    /// The armed item put down where a pixel's ray first meets an entity or the
    /// ground (floor and grid snap honoured); null: nothing there.
    std::optional<int> place_at(float x, float y, float width, float height);
    /// `item` put down where the view's centre ray meets the level (the
    /// camera's aim), in a view of `width` x `height`; null: nothing there.
    std::optional<int> place_ahead(const PlaceItem& item, float width,
                                   float height);

private:
    /// The palette of the shown level's layer for the current kind (rebuilt
    /// when either changes).
    const std::vector<PlaceItem>& palette();
    /// item added on the shown level at world point at (one undo step) and
    /// selected: its key.
    std::optional<int> put_down(const PlaceItem& item, const retroeng::Vec3& at);

    EditorSession& session_;
    ShownLevel& shown_;
    Selection& selection_;
    ViewPicker& picker_;
    ViewClick& click_;
    PlaceKind kind_ = PlaceKind::Robot;
    std::string filter_;
    /// The palette's cache: the layer, its edits and the kind it is for.
    std::string palette_layer_;
    std::size_t palette_edits_ = 0;
    std::optional<PlaceKind> palette_kind_;
    std::vector<PlaceItem> palette_;
};

}  // namespace skynet::editor
