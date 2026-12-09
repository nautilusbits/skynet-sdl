#include "editor/entity_arrange.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <numeric>
#include <string>
#include <utility>
#include <vector>

#include "retroeng/editor/snap.h"
#include "editor/edit_document.h"

namespace skynet::editor {
namespace {

using formats::MapEntity;

int round_away(double value) {
    return value >= 0.0 ? static_cast<int>(std::floor(value + 0.5))
                        : static_cast<int>(std::ceil(value - 0.5));
}

}  // namespace

int EntityArrange::lift(int variant) {
    switch (variant) {
        case 3: return 0x10;
        case 2: return 64;
        default: return 0;
    }
}

std::string EntityArrange::move_merge(const std::vector<int>& keys) {
    std::string text = "move ";
    for (std::size_t i = 0; i < keys.size(); ++i) {
        if (i != 0) {
            text += ',';
        }
        text += std::to_string(keys[i]);
    }
    return text;
}

bool EntityArrange::move(EditDocument& doc, const std::string& layer,
                         const std::map<int, Position>& to,
                         const std::string& label) {
    const formats::MapFile& map = doc.map(layer);
    std::vector<std::pair<int, Position>> changed;
    for (const auto& [key, at] : to) {
        const MapEntity* e = map.try_get_entity_at(key);
        if (e != nullptr &&
            Position{e->x, e->y, e->z} != at) {
            changed.emplace_back(key, at);
        }
    }
    if (changed.empty()) {
        return false;
    }

    std::vector<int> all_keys;
    all_keys.reserve(to.size());
    for (const auto& [key, at] : to) {
        (void)at;
        all_keys.push_back(key);
    }

    doc.group(
        label,
        [&] {
            for (const auto& [key, at] : changed) {
                doc.set_fields(layer, key,
                               {{"x", at.x}, {"y", at.y}, {"z", at.z}},
                               std::nullopt, label);
            }
        },
        nullptr, [all_keys] { return move_merge(all_keys); });
    return true;
}

bool EntityArrange::snap_to_grid(EditDocument& doc, const std::string& layer,
                                 const std::vector<int>& keys, int grid) {
    std::map<int, Position> to;
    for (const MapEntity& e : entities(doc, layer, keys)) {
        to[e.file_offset] = Position{retroeng::editor::Snap::grid(e.x, grid), e.y,
                                     retroeng::editor::Snap::grid(e.z, grid)};
    }
    return arrange(doc, layer, to, "Snap to grid");
}

bool EntityArrange::align(EditDocument& doc, const std::string& layer,
                          const std::vector<int>& keys, ArrangeAxis axis,
                          AlignTo to) {
    const std::vector<MapEntity> list = entities(doc, layer, keys);
    std::vector<int> values;
    values.reserve(list.size());
    for (const MapEntity& e : list) {
        values.push_back(world(e, axis));
    }
    const std::vector<int> set = aligned(values, to);
    const char* axis_name = axis == ArrangeAxis::X
                                ? "X"
                                : (axis == ArrangeAxis::Y ? "Y" : "Z");
    const char* to_name = to == AlignTo::Min
                              ? "Min"
                              : (to == AlignTo::Max ? "Max" : "Centre");
    return arrange(doc, layer, with(list, axis, set),
                   std::string("Align ") + axis_name + " " + to_name);
}

bool EntityArrange::distribute(EditDocument& doc, const std::string& layer,
                               const std::vector<int>& keys,
                               ArrangeAxis axis) {
    const std::vector<MapEntity> list = entities(doc, layer, keys);
    std::vector<int> values;
    values.reserve(list.size());
    for (const MapEntity& e : list) {
        values.push_back(world(e, axis));
    }
    const std::vector<int> set = distributed(values);
    const char* axis_name = axis == ArrangeAxis::X
                                ? "X"
                                : (axis == ArrangeAxis::Y ? "Y" : "Z");
    return arrange(doc, layer, with(list, axis, set),
                   std::string("Distribute ") + axis_name);
}

bool EntityArrange::drop(
    EditDocument& doc, const std::string& layer, const std::vector<int>& keys,
    const std::function<std::optional<float>(const MapEntity&,
                                             const retroeng::Vec3&)>& floor,
    const std::function<float(const MapEntity&)>& foot) {
    std::map<int, Position> to;
    for (const MapEntity& e : entities(doc, layer, keys)) {
        const float depth = foot(e);
        const retroeng::Vec3 feet(static_cast<float>(e.x),
                                  static_cast<float>(-e.y) - depth,
                                  static_cast<float>(-e.z));
        if (const std::optional<float> y = floor(e, feet)) {
            to[e.file_offset] =
                Position{e.x, -round_away(static_cast<double>(*y) + depth), e.z};
        }
    }
    return arrange(doc, layer, to, "Drop to floor");
}

std::vector<int> EntityArrange::aligned(const std::vector<int>& values,
                                        AlignTo to) {
    if (values.empty()) {
        return {};
    }

    const auto [low, high] = std::minmax_element(values.begin(), values.end());
    int value = 0;
    switch (to) {
        case AlignTo::Min: value = *low; break;
        case AlignTo::Max: value = *high; break;
        default:
            value = round_away((static_cast<double>(*low) + *high) / 2.0);
            break;
    }
    return std::vector<int>(values.size(), value);
}

std::vector<int> EntityArrange::distributed(const std::vector<int>& values) {
    std::vector<int> result = values;
    if (values.size() < 3) {
        return result;
    }

    std::vector<std::size_t> order(values.size());
    std::iota(order.begin(), order.end(), 0);
    std::stable_sort(order.begin(), order.end(),
                     [&](std::size_t a, std::size_t b) {
                         return values[a] < values[b];
                     });
    const int first = values[order.front()];
    const int last = values[order.back()];
    for (std::size_t n = 0; n < order.size(); ++n) {
        result[order[n]] = round_away(
            first + (static_cast<double>(last) - first) *
                        static_cast<double>(n) /
                        static_cast<double>(order.size() - 1));
    }
    return result;
}

std::vector<MapEntity> EntityArrange::entities(EditDocument& doc,
                                               const std::string& layer,
                                               const std::vector<int>& keys) {
    const formats::MapFile& map = doc.map(layer);
    std::vector<MapEntity> list;
    std::vector<int> seen;
    for (const int key : keys) {
        if (std::find(seen.begin(), seen.end(), key) != seen.end()) {
            continue;
        }
        seen.push_back(key);
        if (const MapEntity* e = map.try_get_entity_at(key)) {
            list.push_back(*e);
        }
    }
    return list;
}

int EntityArrange::world(const MapEntity& e, ArrangeAxis axis) {
    switch (axis) {
        case ArrangeAxis::X: return e.x;
        case ArrangeAxis::Y: return -e.y;
        default: return -e.z;
    }
}

std::map<int, Position> EntityArrange::with(
    const std::vector<MapEntity>& list, ArrangeAxis axis,
    const std::vector<int>& values) {
    std::map<int, Position> to;
    for (std::size_t i = 0; i < list.size() && i < values.size(); ++i) {
        const MapEntity& e = list[i];
        const int v = values[i];
        switch (axis) {
            case ArrangeAxis::X:
                to[e.file_offset] = Position{v, e.y, e.z};
                break;
            case ArrangeAxis::Y:
                to[e.file_offset] = Position{e.x, -v, e.z};
                break;
            default:
                to[e.file_offset] = Position{e.x, e.y, -v};
                break;
        }
    }
    return to;
}

bool EntityArrange::arrange(EditDocument& doc, const std::string& layer,
                            const std::map<int, Position>& to,
                            const std::string& label) {
    doc.end_drag();
    const bool moved = move(doc, layer, to, label);
    doc.end_drag();
    return moved;
}

}  // namespace skynet::editor
