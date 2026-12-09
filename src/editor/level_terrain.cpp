#include "editor/level_terrain.h"

#include <filesystem>
#include <fstream>
#include <iterator>
#include <set>
#include <utility>

#include "retroeng/editor/undo_stack.h"
#include "retroeng/physics/height_field.h"
#include "assets/mods/map_terrains.h"
#include "editor/edit_document.h"
#include "editor/editor_session.h"
#include "editor/editor_window.h"
#include "editor/live_ground.h"
#include "editor/shown_level.h"
#include "editor/terrain_edit.h"
#include "editor/terrain_mode.h"
#include "editor/terrain_mode_model.h"
#include "editor/terrain_mode_view.h"
#include "formats/wld_terrain.h"
#include "render/level.h"
#include "world/collision/level_collision.h"
#include "world/terrain.h"

namespace skynet::editor {

LevelTerrain::LevelTerrain(EditorSession& session, ShownLevel& shown,
                           EditorWindow& window)
    : session_(session), shown_(shown), window_(window) {}

LevelTerrain::~LevelTerrain() = default;

TerrainModeView* LevelTerrain::view(TerrainModelUse use) {
    if (!shown_.level() || !session_.data() || !session_.doc() ||
        !window_.renderer() || shown_.level()->wld() == nullptr) {
        return nullptr;
    }

    follow_document();

    if (terrain_view_ && &terrain_view_->level() == shown_.level()) {
        return terrain_view_.get();
    }

    auto it = terrain_models_.find(shown_.level()->number());
    if (it == terrain_models_.end()) {
        if (use == TerrainModelUse::Existing) {
            return nullptr;
        }

        std::unique_ptr<TerrainModeModel> made =
            new_model(shown_.level()->number(), *session_.doc());
        if (!made) {
            return nullptr;
        }
        it = terrain_models_.emplace(shown_.level()->number(), std::move(made))
                 .first;
    }

    // A level built again (another instance, an entity edit) bakes the DOS
    // ground: an edited field draws over it.
    terrain_ground_ = std::make_unique<Terrain>(
        *window_.renderer(), *shown_.level()->wld(), shown_.level()->textures(),
        shown_.level()->palette());
    terrain_view_ = std::make_unique<TerrainModeView>(
        *window_.renderer(), *shown_.level(), *it->second,
        terrain_ground_.get(), shown_.surfaces());
    if (terrain_edited_.count(it->second.get()) != 0) {
        terrain_view_->activate();
    }

    return terrain_view_.get();
}

void LevelTerrain::level_changed() {
    terrain_view_.reset();
    terrain_ground_.reset();
    live_ground_of_ = nullptr;
    live_ground_.reset();
}

void LevelTerrain::refresh_ground(TerrainModeView* view) {
    if (view == nullptr) {
        return;
    }

    if (live_ground_of_ == &view->level() && live_ground_) {
        for (const GridRect& cells : view->changed()) {
            live_ground_->apply(view->model(), cells);
        }
    }
}

retroeng::physics::HeightField* LevelTerrain::ground_field() {
    if (!shown_.level()) {
        return nullptr;
    }

    if (live_ground_of_ != shown_.level()) {
        bool edited = false;
        const auto it = terrain_models_.find(shown_.level()->number());
        if (it != terrain_models_.end() &&
            terrain_edited_.count(it->second.get()) != 0) {
            edited = true;
        }

        const formats::WldTerrain* wld =
            edited ? it->second->ground() : shown_.level()->wld();
        live_ground_of_ = shown_.level();
        live_ground_ =
            wld != nullptr
                ? std::make_unique<LiveGround>(LevelCollision::ground(*wld))
                : nullptr;
    }

    return live_ground_ ? &live_ground_->field() : nullptr;
}

std::optional<std::vector<std::uint8_t>> LevelTerrain::edited_wld(int map) {
    const auto it = terrain_models_.find(map);
    return it == terrain_models_.end() ? std::nullopt : it->second->edited();
}

std::vector<std::string> LevelTerrain::save(const std::string& folder) {
    std::vector<std::string> written;
    for (const auto& entry : terrain_models_) {
        const std::optional<std::string> path = entry.second->save(folder);
        if (path) {
            written.push_back(*path);
        }
    }
    return written;
}

void LevelTerrain::write_copies(const std::string& folder) {
    for (const auto& entry : terrain_models_) {
        entry.second->write_copy(folder);
    }
}

void LevelTerrain::follow_document() {
    if (terrain_doc_ == session_.doc()) {
        return;
    }
    terrain_doc_ = session_.doc();
    terrain_view_.reset();
    terrain_ground_.reset();
    terrain_models_.clear();
    terrain_edits_.clear();
    terrain_edited_.clear();
    live_ground_of_ = nullptr;
    live_ground_.reset();
}

std::vector<std::unique_ptr<retroeng::editor::UndoCommand>>
LevelTerrain::restore(const std::string& folder, const std::string& label) {
    std::vector<std::unique_ptr<retroeng::editor::UndoCommand>> steps;
    EditDocument* const doc = session_.doc();
    if (doc == nullptr || session_.data() == nullptr) {
        return steps;
    }
    follow_document();

    // Each map's WLD the copy holds, its model made when the map was never
    // shown; a step that throws takes back the ones before it.
    std::set<int> maps;
    for (const std::string& layer : doc->layers()) {
        maps.insert(doc->map_number(layer));
    }
    try {
        for (const int map : maps) {
            const std::filesystem::path path =
                std::filesystem::u8path(folder) /
                std::filesystem::u8path(mods::MapTerrains::path_of(map));
            if (!std::filesystem::exists(path)) {
                continue;
            }

            auto it = terrain_models_.find(map);
            if (it == terrain_models_.end()) {
                std::unique_ptr<TerrainModeModel> made = new_model(map, *doc);
                if (!made) {
                    continue;
                }
                it = terrain_models_.emplace(map, std::move(made)).first;
            }

            const std::vector<std::uint8_t> bytes =
                EditDocument::read_restored(path);
            std::unique_ptr<retroeng::editor::UndoCommand> step =
                terrain_edits_.at(map)->restore(bytes, label);
            if (step) {
                terrain_edited_.insert(it->second.get());
                steps.push_back(std::move(step));
            }
        }
    } catch (...) {
        for (auto step = steps.rbegin(); step != steps.rend(); ++step) {
            (*step)->undo();
        }
        throw;
    }

    // The shown level draws its field again, the restored one in.
    level_changed();
    return steps;
}

int LevelTerrain::changes_in(const std::string& folder) {
    EditDocument* const doc = session_.doc();
    if (doc == nullptr || session_.data() == nullptr) {
        return 0;
    }
    follow_document();

    // Each WLD of the copy against the terrain now: the edited one, else the
    // one the game loads.
    std::set<int> maps;
    for (const std::string& layer : doc->layers()) {
        maps.insert(doc->map_number(layer));
    }
    int changed = 0;
    for (const int map : maps) {
        const std::filesystem::path path =
            std::filesystem::u8path(folder) /
            std::filesystem::u8path(mods::MapTerrains::path_of(map));
        if (!std::filesystem::exists(path)) {
            continue;
        }
        const auto edit = terrain_edits_.find(map);
        const std::optional<std::vector<std::uint8_t>> now =
            edit != terrain_edits_.end()
                ? std::optional<std::vector<std::uint8_t>>(
                      edit->second->to_bytes())
                : session_.data()->wld_bytes(map);
        changed += now != EditDocument::read_restored(path) ? 1 : 0;
    }
    return changed;
}

std::unique_ptr<TerrainModeModel> LevelTerrain::new_model(int map,
                                                          EditDocument& doc) {
    std::unique_ptr<TerrainEdit> terrain =
        TerrainEdit::open(*session_.data(), map, &doc.history());
    if (!terrain) {
        return nullptr;
    }

    std::unique_ptr<TerrainModeModel> model =
        std::make_unique<TerrainModeModel>(*terrain);
    terrain_edits_[map] = std::move(terrain);
    return model;
}

void LevelTerrain::mark_edited(const TerrainModel& model) {
    terrain_edited_.insert(&model);
}

void LevelTerrain::forget_document() {
    level_changed();
    terrain_doc_ = nullptr;
    terrain_models_.clear();
    terrain_edits_.clear();
    terrain_edited_.clear();
}

}  // namespace skynet::editor
