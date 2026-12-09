#include "editor/model_section.h"

#include <algorithm>
#include <cstddef>
#include <optional>
#include <stdexcept>

#include <imgui.h>

#include "retroeng/core/log.h"
#include "assets/mods/robot_replacement.h"
#include "core/look.h"
#include "data/table_rows.h"
#include "editor/editor_session.h"
#include "editor/editor_tables.h"
#include "editor/editor_window.h"
#include "editor/mission_opener.h"
#include "editor/model_viewer_host.h"
#include "editor/robot_type_edits.h"
#include "editor/save_slot.h"
#include "editor/table_grid.h"
#include "editor/tables_window.h"
#include "editor/view_choices.h"
#include "gameplay/enemies/enemy_models.h"

namespace skynet::editor {

namespace {

bool same_model(const EntityModel& a, const EntityModel& b) {
    return a.slot == b.slot && a.name == b.name;
}

}  // namespace

ModelSection::ModelSection(EditorSession& session, EditorWindow& window,
                           const ViewChoices& view, SaveSlot& save_slot,
                           MissionOpener& opener, EditorTables& tables,
                           ModelViewerHost& model_host)
    : session_(session),
      window_(window),
      view_(view),
      save_slot_(save_slot),
      opener_(opener),
      tables_(tables),
      model_host_(model_host) {}

void ModelSection::draw(const formats::MapFile& map,
                        const std::vector<formats::MapEntity>& entities,
                        TableGrid* robots) {
    std::vector<EntityModel> models;
    for (const formats::MapEntity& entity : entities) {
        const EntityModel model = model_of(map, entity, robots);
        const bool seen = std::any_of(models.begin(), models.end(),
                                      [&model](const EntityModel& other) {
                                          return same_model(other, model);
                                      });
        if (!seen) {
            models.push_back(model);
        }
    }

    if (models.size() != std::size_t{1} ||
        models.front().slot == ModelSlot::None ||
        !ImGui::CollapsingHeader("Model", ImGuiTreeNodeFlags_DefaultOpen)) {
        return;
    }

    const EntityModel& model = models.front();
    std::string line;
    switch (model.slot) {
        case ModelSlot::Prop:
            line = model.name + ": every " + model.name + " in the game";
            break;
        case ModelSlot::Robot:
            line = model.name + mods::RobotReplacement::suffix +
                   ".glb: every robot built on " + model.name;
            break;
        default:
            line = "sprite " + model.name + ": everything drawn as it";
            break;
    }
    ImGui::TextUnformatted(line.c_str());
    const std::optional<std::string> folder = save_slot_.folder();
    if (!folder) {
        ImGui::TextDisabled(
            "%s", "File > Save As picks the mod a replacement goes to.");
        return;
    }

    if (ImGui::Button("Replace model...")) {
        window_.dialogs().open_file(
            window_.window(), std::nullopt,
            [this, model](std::optional<std::string> picked) {
                if (picked) {
                    retroeng::Log::info("Edit", replace(model, *picked));
                }
            },
            "Replace " + model.name + " with a 3D model (.glb)");
    }

    if (model.replaced(*folder, sprite_grid(model))) {
        ImGui::SameLine();
        if (ImGui::Button("Remove replacement")) {
            retroeng::Log::info("Edit", remove(model));
        }
    }

    if (view_.settings.look != Look::Enhanced) {
        ImGui::TextDisabled("%s", "A replacement shows in the ENHANCED look.");
    }
}

EntityModel ModelSection::model_of(const formats::MapFile& map,
                                   const formats::MapEntity& entity,
                                   TableGrid* robots) {
    return EntityModel::of(
        map, entity, [robots](int type) -> std::optional<std::string> {
            return robots != nullptr ? RobotTypeEdits::model_file(*robots, type)
                                     : std::nullopt;
        });
}

std::string ModelSection::replace(const EntityModel& model,
                                  const std::string& glb) {
    const std::optional<std::string> folder = save_slot_.folder();
    if (!folder) {
        return "No mod to write to (File > Save As picks one)";
    }

    int frames = 1;
    if (model.slot == ModelSlot::Prop && session_.data() != nullptr) {
        enemies::EnemyModels models(session_.data());
        if (const enemies::EnemyModelInfo* info =
                models.get(model.name + ".3D")) {
            frames = info->frames;
        }
    }

    try {
        // A sprite's .glb is copied in before its row is set: mounted at once
        // so the row's model reads.
        const std::string said =
            model.replace(session_.history(), *folder, glb, sprite_grid(model),
                          frames, [this] { files_changed(); });
        return said + "; Edit > Undo takes it back";
    } catch (const std::runtime_error& e) {
        return model.name + ": not replaced (" + e.what() + ")";
    }
}

std::string ModelSection::remove(const EntityModel& model) {
    const std::optional<std::string> folder = save_slot_.folder();
    if (!folder) {
        return "No mod to write to (File > Save As picks one)";
    }

    try {
        return model.remove(session_.history(), *folder, sprite_grid(model),
                            [this] { files_changed(); });
    } catch (const std::runtime_error& e) {
        return model.name + ": not removed (" + e.what() + ")";
    }
}

TableGrid* ModelSection::sprite_grid(const EntityModel& model) {
    return model.slot == ModelSlot::Sprite && tables_.window() != nullptr
               ? tables_.window()->grid(data::table_names::sprite_models)
               : nullptr;
}

void ModelSection::files_changed() {
    model_host_.models_changed();
    // C# Stopwatch.GetTimestamp(): the level bakes again at the next frame.
    opener_.rebuild_at(1);
}

}  // namespace skynet::editor
