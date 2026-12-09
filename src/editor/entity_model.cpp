#include "editor/entity_model.h"

#include <utility>

#include "editor/editor_world.h"
#include "editor/table_grid.h"
#include "formats/map_file.h"
#include "assets/mods/sprite_models.h"

namespace skynet::editor {

namespace {

constexpr const char* no_model = "This entity draws no model a mod replaces";

}  // namespace

EntityModel EntityModel::of(
    const formats::MapFile& map, const formats::MapEntity& entity,
    const std::function<std::optional<std::string>(int)>& robot_model) {
    switch (EditorWorld::kind_of(entity)) {
        case EntityKind::Prop:
        case EntityKind::Actor:
            if (const std::string name = map.entity_name(entity);
                !name.empty()) {
                return {ModelSlot::Prop, ModelReplace::name_of(name)};
            }
            break;
        case EntityKind::Robot:
            if (const std::optional<std::string> file =
                    robot_model(entity.enemy_type)) {
                return {ModelSlot::Robot, ModelReplace::name_of(*file)};
            }
            break;
        case EntityKind::Pickup:
        case EntityKind::Sprite:
            return {ModelSlot::Sprite,
                    mods::SpriteModels::key_of(entity.sprite_index)};
        case EntityKind::Light:
        case EntityKind::Marker:
            break;
    }
    return {ModelSlot::None, ""};
}

bool EntityModel::replaced(const std::string& mod_folder,
                           const TableGrid* sprites) const {
    switch (slot) {
        case ModelSlot::Prop:
            return ModelReplace::has(mod_folder, name, ModelTarget::Prop);
        case ModelSlot::Robot:
            return ModelReplace::has(mod_folder, name, ModelTarget::Robot);
        case ModelSlot::Sprite: {
            if (sprites == nullptr) {
                return false;
            }
            const Row* row = sprites->row(name);
            return row != nullptr && sprites->row_changed(*row);
        }
        case ModelSlot::None:
            break;
    }
    return false;
}

std::string EntityModel::replace(retroeng::editor::UndoStack& history,
                                 const std::string& mod_folder,
                                 const std::string& glb, TableGrid* sprites,
                                 int dos_frames,
                                 std::function<void()> changed) const {
    switch (slot) {
        case ModelSlot::Prop:
            return ModelReplace::replace(history, mod_folder, name,
                                         ModelTarget::Prop, glb, dos_frames,
                                         std::move(changed));
        case ModelSlot::Robot:
            return ModelReplace::replace(history, mod_folder, name,
                                         ModelTarget::Robot, glb, 1,
                                         std::move(changed));
        case ModelSlot::Sprite:
            if (sprites != nullptr) {
                const auto result = ModelReplace::sprite(
                    *sprites, history, mod_folder, name, glb);
                if (changed) {
                    changed();
                }
                return result.first;
            }
            break;
        case ModelSlot::None:
            break;
    }
    return no_model;
}

std::string EntityModel::remove(retroeng::editor::UndoStack& history,
                                const std::string& mod_folder,
                                TableGrid* sprites,
                                std::function<void()> changed) const {
    switch (slot) {
        case ModelSlot::Prop:
            return ModelReplace::remove(history, mod_folder, name,
                                        ModelTarget::Prop, std::move(changed));
        case ModelSlot::Robot:
            return ModelReplace::remove(history, mod_folder, name,
                                        ModelTarget::Robot, std::move(changed));
        case ModelSlot::Sprite:
            if (sprites != nullptr) {
                const std::string said =
                    ModelReplace::remove_sprite(*sprites, history, name);
                if (changed) {
                    changed();
                }
                return said;
            }
            break;
        case ModelSlot::None:
            break;
    }
    return no_model;
}

}  // namespace skynet::editor
