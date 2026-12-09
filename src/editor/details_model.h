#pragma once

// The Details panel's model, without ImGui: what is selected on the shown
// level (the records as the document has them now), its header, its sections
// (EntityDetails), and the edits a row or a position field makes.
//
//   DetailsPanel (ImGui) --> DetailsModel --> EntityDetails, EditDocument

#include <array>
#include <optional>
#include <string>
#include <vector>

#include "editor/entity_details.h"
#include "editor/panel_units.h"
#include "formats/map_file.h"

namespace skynet::editor {

class EditorAssets;
class EditorSession;
class Selection;
class ShownLevel;
class TableGrid;

/// The selected entities of the shown level: the primary first, then the
/// extra ones of its instance.
struct DetailsSubject {
    std::string layer;
    const formats::MapFile* map = nullptr;
    std::vector<formats::MapEntity> entities;
    std::vector<int> keys;
};

/// The lines above the rows: the entity's label and where it is, or how many
/// are selected.
struct DetailsHeader {
    std::string title;
    std::string note;
};

class DetailsModel {
public:
    static constexpr const char* position_property = "DOS position";
    static constexpr const char* angles_property = "angles (pitch, yaw, roll)";

    DetailsModel(EditorSession& session, ShownLevel& shown, Selection& selection,
                 EditorAssets& assets);

    /// None: nothing of the shown level's document is selected (an instance,
    /// another level: the read-only properties then).
    std::optional<DetailsSubject> subject() const;
    static DetailsHeader header(const DetailsSubject& subject);
    std::vector<DetailSection> sections(const DetailsSubject& subject) const;
    /// The Tables grid's robots rows (null: they do not read).
    TableGrid* robots() const;

    /// `row` set to `value` on the subject's entities; a value that does not
    /// fit the map logged.
    void set(const std::string& layer, const std::vector<int>& keys,
             const DetailRow& row, int value, DetailCommit commit);
    /// A dragged number as stored: an angle wrapped round.
    static int stored(const DetailRow& row, int value);
    static bool is_angle(const DetailRow& row);
    /// The units the panel shows `row` in: degrees for an angle, world height
    /// for Y.
    static PanelUnit unit(const DetailRow& row);
    static bool is_position(const DetailRow& row);

    /// A read-only property's three editable fields (position or angles of
    /// the selected entity); none: shown as text.
    std::optional<std::array<int, 3>> fields(const std::string& property) const;
    /// The property's fields set (one step, merged while dragged).
    void set_fields(const std::string& property, const std::array<int, 3>& values);
    /// A drag of a field begins or ends: the next edit is a step of its own.
    void end_drag();

private:
    EditorSession& session_;
    ShownLevel& shown_;
    Selection& selection_;
    EditorAssets& assets_;
};

}  // namespace skynet::editor
