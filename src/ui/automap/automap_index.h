#pragma once

// Port of SkyNet.Game/Automap/AutomapIndex.cs: the map's records the automap
// knows of (SKYNET.EXE v1.01): variant-1 meshes that are not actors (no
// robots, lights, sprites, pickups or markers). mark() stands in for DOS's
// FUN_00136fb1, which after every frame marks seen (flags bit 0x80) each object
// a face of which its renderer drew: here, each box the view's frustum holds
// within the far clip. shown() is FUN_0013e300's window: the seen records whose
// home cell is within two cells of the eye.
//
//   cz+2 . . . . .
//   cz+1 . . . . .
//   cz   . . E . .    E = the eye's cell (x >> 10, z >> 10 in DOS's axes)
//   cz-1 . . . . .
//   cz-2 . . . . .

#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "retroeng/core/math.h"
#include "retroeng/physics/primitives.h"

namespace skynet::formats {
class MapFile;
class Model3D;
}  // namespace skynet::formats

namespace skynet::automap {

/// A record the automap can show: a placed mesh, its home cell (DOS's grid,
/// 1024 units) and its box in the world.
struct AutomapEntry {
    int offset = 0;
    int cell_x = 0;
    int cell_z = 0;
    retroeng::physics::Box bounds;
};

class AutomapSeen;

class AutomapIndex {
public:
    /// DOS's map cell (1024 units).
    static constexpr float cell_size = 1024.0f;
    /// Cells either side of the eye's (5 x 5).
    static constexpr int reach = 2;

    AutomapIndex() = default;
    explicit AutomapIndex(std::vector<AutomapEntry> entries)
        : entries_(std::move(entries)) {}

    const std::vector<AutomapEntry>& entries() const { return entries_; }
    bool empty() const { return entries_.empty(); }

    /// The map's meshes with their models' boxes as placed
    /// (LevelCollision::placement); a record whose model is missing is left
    /// out. `model` gives a model by its file name ("CRATE.3D"), or null.
    static AutomapIndex build(
        const formats::MapFile& map,
        const std::function<const formats::Model3D*(const std::string&)>&
            model);

    /// Marks seen what `view_projection` holds within `far` of `eye`.
    void mark(AutomapSeen& seen, const retroeng::Mat4& view_projection,
              const retroeng::Vec3& eye, float far) const;

    /// The seen records whose home cell is in the 5 x 5 cells round `eye`.
    std::vector<const AutomapEntry*> shown(const AutomapSeen& seen,
                                           const retroeng::Vec3& eye) const;

    /// A model's frame-0 box in its own Y-up axes; nullopt without faces.
    static std::optional<retroeng::physics::Box> box_of(
        const formats::Model3D& model);

    /// False when every corner of `bounds` lies past one clip plane (the box
    /// is surely out of view).
    static bool in_view(const retroeng::physics::Box& bounds,
                        const retroeng::Mat4& view_projection);

private:
    std::vector<AutomapEntry> entries_;
};

}  // namespace skynet::automap
