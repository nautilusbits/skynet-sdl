#include "gameplay/vehicles/map_border.h"

#include <algorithm>
#include <limits>
#include <utility>

#include "formats/map_file.h"
#include "gameplay/player/player_controller.h"

namespace skynet::vehicles {

MapBorder::MapBorder(std::vector<BorderBox> boxes,
                     std::optional<BorderBox> extent)
    : boxes_(std::move(boxes)), extent_(extent) {}

const MapBorder& MapBorder::none() {
    static const MapBorder border({});
    return border;
}

MapBorder MapBorder::from(const formats::MapFile& map) {
    std::vector<BorderBox> boxes;
    for (int type = first_type; type <= last_type; ++type) {
        std::vector<retroeng::Vec2> points;
        for (const formats::MapEntity& entity : map.entities()) {
            if (entity.variant() == formats::MapEntityVariant::Sprite &&
                entity.is_marker() && entity.marker_type == type) {
                points.push_back(retroeng::Vec2{
                    static_cast<float>(entity.x), -static_cast<float>(entity.z)});
            }
        }
        for (std::size_t i = 0; i + 1 < points.size(); i += 2) {
            boxes.push_back(BorderBox{
                retroeng::Vec2{std::min(points[i].x, points[i + 1].x),
                               std::min(points[i].y, points[i + 1].y)},
                retroeng::Vec2{std::max(points[i].x, points[i + 1].x),
                               std::max(points[i].y, points[i + 1].y)}});
        }
    }

    // DOS 0x100 .. grid * 0x400 - 0x101 on x and z; world z is -DOS z.
    constexpr int tile = 0x400;
    const retroeng::Vec2 far{
        static_cast<float>(map.grid_width() * tile - extent_inset - 1),
        static_cast<float>(map.grid_height() * tile - extent_inset - 1)};
    const BorderBox extent{
        retroeng::Vec2{static_cast<float>(extent_inset), -far.y},
        retroeng::Vec2{far.x, -static_cast<float>(extent_inset)}};
    return MapBorder(std::move(boxes), extent);
}

int MapBorder::box_at(const retroeng::Vec3& p) const {
    for (std::size_t i = 0; i < boxes_.size(); ++i) {
        const BorderBox& box = boxes_[i];
        if (p.x >= box.min.x && p.x < box.max.x && p.z >= box.min.y &&
            p.z < box.max.y) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

bool MapBorder::inside(const retroeng::Vec3& p) const { return box_at(p) >= 0; }

bool MapBorder::band(float edge, int boxes) {
    if (edge > hint_margin || boxes > 1) {
        hinted_ = false;
        return false;
    }

    if (hinted_) {
        return false;
    }

    hinted_ = true;
    return true;
}

std::optional<float> MapBorder::extent_edge(const retroeng::Vec3& p) const {
    if (!extent_) {
        return std::numeric_limits<float>::infinity();
    }

    const BorderBox& e = *extent_;
    if (p.x < e.min.x || p.x > e.max.x || p.z < e.min.y || p.z > e.max.y) {
        return std::nullopt;
    }

    return std::min(std::min(p.x - e.min.x, e.max.x - p.x),
                    std::min(p.z - e.min.y, e.max.y - p.z));
}

int MapBorder::box_count(const retroeng::Vec3& p) const {
    int count = 0;
    for (const BorderBox& box : boxes_) {
        if (p.x >= box.min.x && p.x < box.max.x && p.z >= box.min.y &&
            p.z < box.max.y) {
            ++count;
        }
    }
    return count;
}

bool MapBorder::clamp(player::PlayerController& body,
                      const retroeng::Vec3& before, bool& hint) {
    hint = false;
    if (body.noclip) {
        return false;
    }

    const retroeng::Vec3 p = body.position;
    const std::optional<float> to_extent = extent_edge(p);
    if (!to_extent) {
        return false;  // FUN_00122789 outside the extent: no hint either way
    }

    if (boxes_.empty()) {
        hint = band(*to_extent, 1);
        return false;
    }

    const int index = box_at(p);
    if (index < 0) {
        if (!inside(before)) {
            return false;
        }

        body.position = before;
        body.velocity = retroeng::Vec3{};
        return true;
    }

    const BorderBox& box = boxes_[static_cast<std::size_t>(index)];
    const float edge =
        std::min(std::min(p.x - box.min.x, box.max.x - p.x),
                 std::min(p.z - box.min.y, box.max.y - p.z));
    hint = band(std::min(edge, *to_extent), box_count(p));
    return false;
}

}  // namespace skynet::vehicles
