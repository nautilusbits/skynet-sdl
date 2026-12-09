#pragma once

// Port of SkyNet.Edit/EntityClipboard.cs: copied entities (Ctrl+C / X / V,
// Ctrl+D). Each record's fields as PlacePalette::fields_of gives them, its
// model by name and the values it takes from its map's per-name defaults. A
// paste adds them to any layer (another map, another mission) as one undo step:
//
//   copied A -next-> B -next-> outside X
//   pasted A'-next-> B'          (X: kept on the same layer, else dropped,
//                                 logged)
//
// a name the target map lacks gets a slot of its own.

#include <map>
#include <optional>
#include <string>
#include <vector>

#include "retroeng/core/math.h"
#include "editor/entity_arrange.h"
#include "formats/map_file.h"

namespace skynet::editor {

class EditDocument;

/// What a duplicate's step merges with: nothing, or the copies' moves after it
/// (Alt+drag).
enum class DuplicateStep { Own, Drag };

class EntityClipboard {
public:
    /// One copied entity: its key there, its add fields, its model name (null:
    /// none), and the fields it took from the map's per-name defaults (written
    /// out when pasted onto another layer).
    struct Item {
        int key = 0;
        std::map<std::string, int> fields;
        std::optional<std::string> name;
        std::map<std::string, int> own;
    };

    /// The layer the entities were copied from.
    const std::string& layer() const { return layer_; }

    /// The entities, the selection's primary first.
    const std::vector<Item>& items() const { return items_; }

    /// The entities `keys` of a layer as they are now; null: none of them is
    /// there.
    static std::optional<EntityClipboard> copy(EditDocument& doc,
                                               const std::string& layer,
                                               const std::vector<int>& keys);

    /// Copies `keys`, then deletes them (one step "Cut").
    static std::optional<EntityClipboard> cut(EditDocument& doc,
                                              const std::string& layer,
                                              const std::vector<int>& keys);

    /// Copies of `keys` moved by `move` (DOS units), one step "Duplicate";
    /// DuplicateStep::Drag: EntityArrange::move of the copies merges into it.
    static std::vector<int> duplicate(EditDocument& doc,
                                      const std::string& layer,
                                      const std::vector<int>& keys,
                                      const Position& move,
                                      DuplicateStep step = DuplicateStep::Own);

    /// The point the copies are placed by (DOS units): the middle of their X
    /// and Z, the lowest feet.
    Position anchor() const;

    /// The move that puts anchor() on the world point `ground`.
    Position move_to(const retroeng::Vec3& ground) const;

    /// The entities added to `layer` moved by `move` (one step "Paste"): their
    /// new keys, in items() order. Links between them point at the copies; a
    /// link outside them stays on the same layer when that entity is there,
    /// else it is dropped (logged).
    std::vector<int> paste(EditDocument& doc, const std::string& layer,
                           const Position& move);

private:
    EntityClipboard(std::string layer, std::vector<Item> items)
        : layer_(std::move(layer)), items_(std::move(items)) {}

    static Item item_of(const formats::MapFile& map,
                        const formats::MapEntity& entity);
    void paste_all(EditDocument& doc, const std::string& layer,
                   const Position& move, std::vector<int>& keys);
    /// The model's name slot in the target map: the same index when it names
    /// the same, another slot that does, else none (no name_index; the name
    /// returned adds a slot).
    static std::optional<std::string> name_for(
        const formats::MapFile& map, const Item& item,
        std::map<std::string, int>& fields);

    std::string layer_;
    std::vector<Item> items_;
};

}  // namespace skynet::editor
