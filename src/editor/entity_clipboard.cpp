#include "editor/entity_clipboard.h"

#include <algorithm>
#include <cmath>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "retroeng/core/log.h"
#include "editor/edit_document.h"
#include "editor/place_palette.h"

namespace skynet::editor {
namespace {

using formats::MapEntity;
using formats::MapEntityVariant;
using formats::MapFile;

std::vector<int> distinct(const std::vector<int>& keys) {
    std::vector<int> unique;
    for (const int key : keys) {
        if (std::find(unique.begin(), unique.end(), key) == unique.end()) {
            unique.push_back(key);
        }
    }
    return unique;
}

}  // namespace

std::optional<EntityClipboard> EntityClipboard::copy(
    EditDocument& doc, const std::string& layer,
    const std::vector<int>& keys) {
    const MapFile& map = doc.map(layer);
    std::vector<Item> items;
    for (const int key : distinct(keys)) {
        if (const MapEntity* e = map.try_get_entity_at(key)) {
            items.push_back(item_of(map, *e));
        }
    }
    if (items.empty()) {
        return std::nullopt;
    }
    return EntityClipboard(layer, std::move(items));
}

std::optional<EntityClipboard> EntityClipboard::cut(
    EditDocument& doc, const std::string& layer, const std::vector<int>& keys) {
    std::optional<EntityClipboard> clip = copy(doc, layer, keys);
    if (!clip) {
        return std::nullopt;
    }

    doc.group("Cut", [&] {
        for (const Item& item : clip->items_) {
            doc.delete_entity(layer, item.key);
        }
    });
    return clip;
}

std::vector<int> EntityClipboard::duplicate(EditDocument& doc,
                                            const std::string& layer,
                                            const std::vector<int>& keys,
                                            const Position& move,
                                            DuplicateStep step) {
    std::optional<EntityClipboard> clip = copy(doc, layer, keys);
    if (!clip) {
        return {};
    }

    std::vector<int> copies;
    std::function<std::string()> merge;
    if (step == DuplicateStep::Drag) {
        merge = [&copies] { return EntityArrange::move_merge(copies); };
    }
    doc.group(
        "Duplicate",
        [&] { copies = clip->paste(doc, layer, move); },
        nullptr, merge);
    return copies;
}

EntityClipboard::Item EntityClipboard::item_of(const MapFile& map,
                                               const MapEntity& e) {
    Item item;
    item.key = e.file_offset;
    item.fields = PlacePalette::fields_of(e);
    if (e.variant() == MapEntityVariant::Mesh && e.name_index >= 0 &&
        static_cast<std::size_t>(e.name_index) < map.names().size() &&
        !map.names()[static_cast<std::size_t>(e.name_index)].empty()) {
        item.name = map.names()[static_cast<std::size_t>(e.name_index)];
    }

    // A mesh on its map's per-name defaults: those values, for a map whose
    // defaults differ.
    if (e.variant() == MapEntityVariant::Mesh && e.uses_defaults) {
        item.own["hitPoints"] = e.hit_points;
        item.own["state"] = e.state_byte;
        if (e.link) {
            item.own["act"] = e.link->act_type;
            item.own["next"] = e.link->next;
            item.own["destroyType"] = e.link->destroy_type;
            item.own["destroyParam"] = e.link->destroy_param;
        }
    }
    return item;
}

Position EntityClipboard::anchor() const {
    int min_x = 0;
    int max_x = 0;
    int min_z = 0;
    int max_z = 0;
    // DOS Y grows downward: the lowest feet are the largest y + lift.
    int feet = 0;
    bool first = true;
    for (const Item& item : items_) {
        const int x = item.fields.at("x");
        const int y = item.fields.at("y");
        const int z = item.fields.at("z");
        const int lift = EntityArrange::lift(item.fields.at("variant"));
        if (first) {
            min_x = max_x = x;
            min_z = max_z = z;
            feet = y + lift;
            first = false;
            continue;
        }
        min_x = std::min(min_x, x);
        max_x = std::max(max_x, x);
        min_z = std::min(min_z, z);
        max_z = std::max(max_z, z);
        feet = std::max(feet, y + lift);
    }
    return Position{(min_x + max_x) / 2, feet, (min_z + max_z) / 2};
}

Position EntityClipboard::move_to(const retroeng::Vec3& ground) const {
    const Position a = anchor();
    return Position{static_cast<int>(std::lround(ground.x)) - a.x,
                    static_cast<int>(std::lround(-ground.y)) - a.y,
                    static_cast<int>(std::lround(-ground.z)) - a.z};
}

std::vector<int> EntityClipboard::paste(EditDocument& doc,
                                        const std::string& layer,
                                        const Position& move) {
    std::vector<int> keys;
    doc.group("Paste", [&] { paste_all(doc, layer, move, keys); });
    return keys;
}

void EntityClipboard::paste_all(EditDocument& doc, const std::string& layer,
                                const Position& move, std::vector<int>& keys) {
    const bool same_layer = layer == layer_;
    std::set<int> copied;
    for (const Item& item : items_) {
        copied.insert(item.key);
    }

    // Pass 1: the adds; a link to a copied entity waits for its key.
    std::vector<std::pair<int, int>> links;
    for (const Item& item : items_) {
        std::map<std::string, int> f = item.fields;
        // Another map's defaults differ; a default link to a copied entity is
        // remapped, so written out too.
        const auto own_next = item.own.find("next");
        if (!same_layer ||
            (own_next != item.own.end() && copied.count(own_next->second) != 0)) {
            for (const auto& [key, value] : item.own) {
                f[key] = value;
            }
        }

        f["x"] += move.x;
        f["y"] += move.y;
        f["z"] += move.z;
        const std::optional<std::string> name = name_for(doc.map(layer), item, f);
        const auto next_at = f.find("next");
        const int next = next_at != f.end() ? next_at->second : 0;
        const bool to_copy = next > 0 && copied.count(next) != 0;
        if (to_copy) {
            f["next"] = 0;
        } else if (next > 0 &&
                   !(same_layer && doc.map(layer).try_get_entity_at(next) != nullptr)) {
            f["next"] = 0;
            retroeng::Log::info(
                "Edit", "Paste: @" + std::to_string(item.key) + "'s link to @" +
                            std::to_string(next) + " (not copied) dropped");
        }

        const int key = doc.add_entity(layer, f, name);
        keys.push_back(key);
        if (to_copy) {
            links.emplace_back(key, next);
        }
    }

    // Pass 2: the links between copies remapped (A -> B becomes A' -> B').
    std::map<int, int> new_key;
    for (std::size_t i = 0; i < items_.size() && i < keys.size(); ++i) {
        new_key[items_[i].key] = keys[i];
    }
    for (const auto& [key, next] : links) {
        doc.set_fields(layer, key, {{"next", new_key.at(next)}}, std::nullopt,
                       "Paste");
    }
}

std::optional<std::string> EntityClipboard::name_for(
    const MapFile& map, const Item& item, std::map<std::string, int>& f) {
    if (!item.name) {
        return std::nullopt;
    }
    const std::string& name = *item.name;
    const std::vector<std::string>& names = map.names();

    int index = -1;
    const auto found = f.find("nameIndex");
    if (found != f.end() && found->second >= 0 &&
        static_cast<std::size_t>(found->second) < names.size() &&
        names[static_cast<std::size_t>(found->second)] == name) {
        index = found->second;
    } else {
        const auto at = std::find(names.begin(), names.end(), name);
        if (at != names.end()) {
            index = static_cast<int>(at - names.begin());
        }
    }
    if (index >= 0) {
        f["nameIndex"] = index;
        return std::nullopt;
    }

    f.erase("nameIndex");
    retroeng::Log::info("Edit", "Paste: name slot " + name + " added");
    return name;
}

}  // namespace skynet::editor
