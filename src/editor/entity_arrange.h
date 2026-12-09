#pragma once

// Port of SkyNet.Edit/EntityArrange.cs: the selection arranged (Unreal's snap,
// align, distribute and End). Each action sets the entities' DOS x, y, z as one
// undo step, nothing when nothing changes. Values are taken on the world axis,
// so "Align Y min" lines the entities up on the lowest of them.

#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "retroeng/core/math.h"
#include "formats/map_file.h"

namespace skynet::editor {

class EditDocument;

/// A world axis of the view (X east, Y up, Z south; DOS has y and z the other
/// way).
enum class ArrangeAxis { X, Y, Z };

/// Where Align puts the selection on an axis: its lowest, middle or highest
/// value.
enum class AlignTo { Min, Centre, Max };

/// A DOS position.
struct Position {
    int x = 0;
    int y = 0;
    int z = 0;

    bool operator==(const Position& other) const {
        return x == other.x && y == other.y && z == other.z;
    }
    bool operator!=(const Position& other) const { return !(*this == other); }
};

class EntityArrange {
public:
    /// How far above its feet an entity's DOS position sits (sprites and
    /// markers 0x10, lights 64).
    static int lift(int variant);

    /// The merge key of a move of exactly `keys` (one per gizmo drag).
    static std::string move_merge(const std::vector<int>& keys);

    /// Sets the DOS positions `to` (key to x, y, z) as one step that later
    /// moves of the same keys merge into (until end_drag); false when none
    /// changes.
    static bool move(EditDocument& doc, const std::string& layer,
                     const std::map<int, Position>& to,
                     const std::string& label = "Move");

    /// X and Z of each entity to the nearest multiple of `grid` (heights stay
    /// on their floors).
    static bool snap_to_grid(EditDocument& doc, const std::string& layer,
                             const std::vector<int>& keys, int grid);

    /// Every entity's `axis` value to the selection's min, centre or max.
    static bool align(EditDocument& doc, const std::string& layer,
                      const std::vector<int>& keys, ArrangeAxis axis,
                      AlignTo to);

    /// The entities spread evenly on `axis` between its two outermost (3 or
    /// more).
    static bool distribute(EditDocument& doc, const std::string& layer,
                           const std::vector<int>& keys, ArrangeAxis axis);

    /// Each entity put down onto the floor under it (End): `floor` gives the
    /// world height of the first surface under a world point (the entity
    /// itself left out; null: nothing), `foot` how far its lowest point is
    /// below its position. The floor is looked for under its feet.
    static bool drop(
        EditDocument& doc, const std::string& layer,
        const std::vector<int>& keys,
        const std::function<std::optional<float>(const formats::MapEntity&,
                                                 const retroeng::Vec3&)>& floor,
        const std::function<float(const formats::MapEntity&)>& foot);

    /// Every value set to the list's min, centre (rounded) or max.
    static std::vector<int> aligned(const std::vector<int>& values, AlignTo to);

    /// The values spaced evenly (rounded) between their min and max, in their
    /// order on the axis (ties by list order): [0, 10, 90, 100] gives
    /// [0, 33, 67, 100]; fewer than 3 stay.
    static std::vector<int> distributed(const std::vector<int>& values);

private:
    static std::vector<formats::MapEntity> entities(
        EditDocument& doc, const std::string& layer,
        const std::vector<int>& keys);
    /// The world value of an axis: DOS y and z point the other way.
    static int world(const formats::MapEntity& e, ArrangeAxis axis);
    static std::map<int, Position> with(const std::vector<formats::MapEntity>& list,
                                        ArrangeAxis axis,
                                        const std::vector<int>& values);
    /// One step of its own (never merged into a drag before it).
    static bool arrange(EditDocument& doc, const std::string& layer,
                        const std::map<int, Position>& to,
                        const std::string& label);
};

}  // namespace skynet::editor
