#pragma once

// Port of SkyNet.Edit/EntityDetails.cs: the Details panel's model (Unreal's
// Details, kept to what the DOS record holds): the rows of the selected
// entities of one layer, a multi-selection's rows being those all of them have
// (a value they differ in is null), and the edits, each one undo step written
// into the layer.
//
//   Transform   x y z (pitch yaw roll: meshes)
//   <kind>      model / robot type, convoy / item / sprite / intensity, range
//   Trigger     act, next, the act's parameters (the trigger graph's own)

#include <optional>
#include <string>
#include <vector>

#include "formats/map_file.h"

namespace skynet::editor {

class EditDocument;

/// How a Details row is edited: a number, on/off, one of a list, or read-only
/// text.
enum class DetailKind { Int, Bool, Choice, Text };

/// Whether the Details panel shows a row; MCP lists every row.
enum class DetailView { Shown, Hidden };

/// How an edit lands on the history: a step of its own, or merged with the
/// drag it continues.
enum class DetailCommit { Step, Drag };

/// One value a Choice row may take.
struct DetailChoice {
    int value = 0;
    std::string label;
};

/// One row of the Details panel: its label, how it is edited, its value (null:
/// the selected entities differ, shown Mixed), its range and the map layer
/// field it writes (null: read-only; `mask`: the state bit a Bool stands for, 0
/// when the field itself is 0 or 1).
struct DetailRow {
    std::string label;
    DetailKind kind = DetailKind::Int;
    std::optional<int> value;
    int min = 0;
    int max = 0;
    std::optional<std::string> field;
    int mask = 0;
    std::vector<DetailChoice> choices;
    std::string text;
    /// The panel's words for the values (MCP keeps the numbers): an Int row's
    /// names make it a combo ("death act": the act names), a Choice row's
    /// replace its labels; `shown` replaces a Text row's text.
    std::vector<DetailChoice> names;
    std::string shown;
    DetailView view = DetailView::Shown;

    bool read_only() const { return !field.has_value(); }
    bool mixed() const { return !value.has_value() && kind != DetailKind::Text; }

    /// What two entities' rows must share to be one row of a multi-selection.
    std::string key() const;

    /// The field's raw value for `wanted` on a record whose state byte is
    /// `state`.
    int raw(int state, int wanted) const {
        return mask == 0 ? wanted
                         : (wanted != 0 ? state | mask : state & ~mask);
    }

    /// The value shown for `wanted`: its choice's label, else the number.
    std::string show(int wanted) const;
};

/// A titled group of rows ("Transform", "Robot", "Trigger").
struct DetailSection {
    std::string title;
    std::vector<DetailRow> rows;
};

class EntityDetails {
public:
    static constexpr const char* transform = "Transform";
    static constexpr const char* trigger = "Trigger";
    /// A value the selected entities differ in (the UI font has no em dash).
    static constexpr const char* mixed = "--";

    /// The sections of `selection` (entities of `map`); `robot_types` are the
    /// robot type picker's choices (the Tables grid's rows, mod robots
    /// included).
    static std::vector<DetailSection> of(
        const formats::MapFile& map,
        const std::vector<formats::MapEntity>& selection,
        const std::vector<DetailChoice>& robot_types);

    /// Sets `row` to `value` on every entity of `keys` (a state bit on each its
    /// own byte), one undo step; DetailCommit::Drag merges a single entity's
    /// run of sets until EditDocument::end_drag(). mods::MapLayerException when
    /// it does not fit.
    static void set(EditDocument& doc, const std::string& layer,
                    const std::vector<int>& keys, const DetailRow& row,
                    int value, DetailCommit commit = DetailCommit::Step);
};

}  // namespace skynet::editor
