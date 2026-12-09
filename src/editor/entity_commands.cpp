#include "editor/entity_commands.h"

#include "retroeng/core/command_args.h"
#include "retroeng/core/command_registry.h"
#include "editor/editor_assets.h"
#include "editor/editor_session.h"
#include "editor/editor_world.h"
#include "editor/entity_model.h"
#include "editor/model_section.h"
#include "editor/selection.h"
#include "editor/shown_level.h"
#include "formats/map_file.h"

namespace skynet::editor {

EntityCommands::EntityCommands(EditorSession& session, ShownLevel& shown,
                               Selection& selection, EditorAssets& assets,
                               ModelSection& models)
    : session_(session),
      shown_(shown),
      selection_(selection),
      assets_(assets),
      models_(models) {}

void EntityCommands::register_commands(
    retroeng::commands::CommandRegistry& commands) {
    using retroeng::commands::CommandArgs;
    commands.add(
        "entity.model", "entity.model <key> <file.glb>",
        [this](const CommandArgs& args) {
            return entity_model(args.word(0), args.word(1));
        },
        "replaces the model shown entity key draws (prop: models/NAME.glb, "
        "robot: its type's NAME.robot.glb, sprite: a sprite_models row) in the "
        "save mod; one undo step");
    commands.add(
        "entity.unmodel", "entity.unmodel <key>",
        [this](const CommandArgs& args) {
            return entity_model(args.word(0), std::nullopt);
        },
        "takes the save mod's replacement of shown entity key's model out "
        "(one undo step)");
    commands.add(
        "entity.add", "entity.add <key>",
        [this](const CommandArgs& args) { return add_selected(args.word(0)); },
        "adds entity key of the shown level to the selection (Ctrl+click)");
}

// entity.model / entity.unmodel: the shown level's entity key's model (glb
// null: removed).
std::string EntityCommands::entity_model(
    const std::string& word, const std::optional<std::string>& glb) {
    int key = 0;
    if (!retroeng::commands::CommandArgs::try_int(word, key)) {
        throw retroeng::commands::CommandUsageException(
            "entity.model <key> <file.glb>");
    }

    if (!shown_.instance() || session_.doc() == nullptr) {
        return "The shown level has no entity " + std::to_string(key);
    }
    const std::optional<std::string> layer = shown_.layer();
    if (!layer) {
        return "The shown level has no entity " + std::to_string(key);
    }

    const formats::MapFile& map = session_.doc()->map(*layer);
    const formats::MapEntity* entity = map.try_get_entity_at(key);
    if (entity == nullptr) {
        return "The shown level has no entity " + std::to_string(key);
    }

    const EntityModel model =
        models_.model_of(map, *entity, assets_.robot_grid());
    if (model.slot == ModelSlot::None) {
        return "@" + std::to_string(key) + " draws no model a mod replaces";
    }

    return glb ? models_.replace(model, *glb) : models_.remove(model);
}

// entity.add: entity key of the shown level added to the selection (a
// Ctrl+click).
std::string EntityCommands::add_selected(const std::string& word) {
    int key = 0;
    if (!retroeng::commands::CommandArgs::try_int(word, key) ||
        !shown_.instance()) {
        throw retroeng::commands::CommandUsageException("entity.add <key>");
    }

    if (!selection_.primary() || selection_.primary()->is_instance() ||
        selection_.primary()->instance != *shown_.instance()) {
        selection_.select(OutlinerItem{*shown_.instance(), key});
        return "Selected @" + std::to_string(key);
    }

    selection_.toggle(OutlinerItem{*shown_.instance(), key});
    return std::to_string(1 + selection_.extra().size()) + " selected";
}

}  // namespace skynet::editor
