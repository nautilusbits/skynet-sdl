// Port of SkyNet.Game/Automap/AutomapIndex.cs.

#include "ui/automap/automap_index.h"

#include <algorithm>
#include <cstddef>
#include <limits>
#include <map>
#include <optional>
#include <string>

#include "retroeng/core/math.h"
#include "formats/map_file.h"
#include "formats/model3d.h"
#include "gameplay/automap/automap_seen.h"
#include "world/collision/level_collision.h"

namespace skynet::automap {
namespace {

using retroeng::Mat4;
using retroeng::Vec3;
using retroeng::physics::Box;

constexpr std::array<Vec3, 8> corners_of(const Box& b) {
    return {Vec3{b.min.x, b.min.y, b.min.z}, Vec3{b.max.x, b.min.y, b.min.z},
            Vec3{b.min.x, b.max.y, b.min.z}, Vec3{b.max.x, b.max.y, b.min.z},
            Vec3{b.min.x, b.min.y, b.max.z}, Vec3{b.max.x, b.min.y, b.max.z},
            Vec3{b.min.x, b.max.y, b.max.z}, Vec3{b.max.x, b.max.y, b.max.z}};
}

// The world box round a local box's corners placed by `placement`.
Box placed(const Box& local, const Mat4& placement) {
    Box box = Box::empty();
    for (const Vec3& corner : corners_of(local)) {
        const Vec3 p = placement.transform_point(corner);
        box.min = Vec3{std::min(box.min.x, p.x), std::min(box.min.y, p.y),
                       std::min(box.min.z, p.z)};
        box.max = Vec3{std::max(box.max.x, p.x), std::max(box.max.y, p.y),
                       std::max(box.max.z, p.z)};
    }
    return box;
}

float distance_to(const Box& b, const Vec3& p) {
    const Vec3 inside{std::clamp(p.x, b.min.x, b.max.x),
                      std::clamp(p.y, b.min.y, b.max.y),
                      std::clamp(p.z, b.min.z, b.max.z)};
    return (inside - p).length();
}

/// Whether all eight `values` are outside the clip test.
template <typename Fn>
bool all_out(const std::array<retroeng::Vec4, 8>& corners, Fn outside) {
    for (const retroeng::Vec4& v : corners) {
        if (!outside(v)) {
            return false;
        }
    }
    return true;
}

}  // namespace

std::optional<Box> AutomapIndex::box_of(const formats::Model3D& model) {
    if (model.faces().empty()) {
        return std::nullopt;
    }

    Box box = Box::empty();
    for (const formats::ModelVertex& vertex : model.vertices()) {
        const formats::Vec3f p = formats::Model3D::to_y_up(vertex);
        box.min = Vec3{std::min(box.min.x, p.x), std::min(box.min.y, p.y),
                       std::min(box.min.z, p.z)};
        box.max = Vec3{std::max(box.max.x, p.x), std::max(box.max.y, p.y),
                       std::max(box.max.z, p.z)};
    }
    return box;
}

AutomapIndex AutomapIndex::build(
    const formats::MapFile& map,
    const std::function<const formats::Model3D*(const std::string&)>& model) {
    std::map<std::string, std::optional<Box>> boxes;
    std::vector<AutomapEntry> entries;
    for (const formats::MapEntity& entity : map.entities()) {
        if (entity.variant() != formats::MapEntityVariant::Mesh ||
            entity.is_actor() || entity.name_index < 0 ||
            entity.name_index >= static_cast<int>(map.names().size())) {
            continue;
        }

        const std::string& name =
            map.names()[static_cast<std::size_t>(entity.name_index)];
        if (name.empty()) {
            continue;
        }

        auto found = boxes.find(name);
        if (found == boxes.end()) {
            const formats::Model3D* loaded = model(name + ".3D");
            found = boxes.emplace(name, loaded != nullptr
                                            ? box_of(*loaded)
                                            : std::nullopt)
                        .first;
        }
        if (!found->second.has_value()) {
            continue;
        }

        entries.push_back(AutomapEntry{
            entity.file_offset, entity.cell_x, entity.cell_z,
            placed(*found->second, LevelCollision::placement(entity))});
    }

    return AutomapIndex(std::move(entries));
}

void AutomapIndex::mark(AutomapSeen& seen, const Mat4& view_projection,
                        const Vec3& eye, float far) const {
    for (const AutomapEntry& entry : entries_) {
        if (seen.contains(entry.offset) || distance_to(entry.bounds, eye) > far ||
            !in_view(entry.bounds, view_projection)) {
            continue;
        }

        seen.mark(entry.offset);
    }
}

std::vector<const AutomapEntry*> AutomapIndex::shown(
    const AutomapSeen& seen, const Vec3& eye) const {
    // DOS's axes: x as the port's, z the port's -Z.
    const int cx = static_cast<int>(std::floor(eye.x / cell_size));
    const int cz = static_cast<int>(std::floor(-eye.z / cell_size));

    std::vector<const AutomapEntry*> out;
    for (const AutomapEntry& entry : entries_) {
        if (std::abs(entry.cell_x - cx) <= reach &&
            std::abs(entry.cell_z - cz) <= reach &&
            seen.contains(entry.offset)) {
            out.push_back(&entry);
        }
    }
    return out;
}

bool AutomapIndex::in_view(const Box& bounds, const Mat4& view_projection) {
    std::array<retroeng::Vec4, 8> clip{};
    std::size_t i = 0;
    for (const Vec3& corner : corners_of(bounds)) {
        clip[i++] = view_projection * retroeng::Vec4{corner.x, corner.y,
                                                     corner.z, 1.0f};
    }

    return !all_out(clip, [](const retroeng::Vec4& v) { return v.x < -v.w; }) &&
           !all_out(clip, [](const retroeng::Vec4& v) { return v.x > v.w; }) &&
           !all_out(clip, [](const retroeng::Vec4& v) { return v.y < -v.w; }) &&
           !all_out(clip, [](const retroeng::Vec4& v) { return v.y > v.w; }) &&
           !all_out(clip, [](const retroeng::Vec4& v) { return v.w <= 0.0f; });
}

}  // namespace skynet::automap
