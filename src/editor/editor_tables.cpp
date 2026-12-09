#include "editor/editor_tables.h"

#include <optional>
#include <utility>

#include "retroeng/core/command_registry.h"
#include "retroeng/core/math.h"
#include "retroeng/editor/undo_stack.h"
#include "editor/assets_host.h"
#include "editor/editor_effects.h"
#include "editor/editor_layout.h"
#include "editor/editor_session.h"
#include "editor/mod_mounts.h"
#include "editor/save_slot.h"
#include "editor/sound_edits.h"
#include "editor/table_hints.h"
#include "editor/table_sources.h"
#include "editor/tables_window.h"
#include "editor/unsaved_robots.h"

namespace skynet::editor {

EditorTables::EditorTables(EditorSession& session, SaveSlot& save_slot,
                           ModMounts& mods, EditorLayout& layout,
                           EditorEffects& effects,
                           retroeng::commands::CommandRegistry& commands)
    : session_(session),
      save_slot_(save_slot),
      mods_(mods),
      layout_(layout),
      effects_(effects),
      commands_(commands) {}

EditorTables::~EditorTables() = default;

void EditorTables::make(AssetsHost* assets) {
    if (session_.data() == nullptr) {
        return;
    }

    // The old window's robots leave the resolver before it goes.
    unsaved_robots_.reset();

    const std::vector<std::string> models =
        assets != nullptr ? assets->model_files()
                          : TableHints::model_files(*session_.data());
    const std::vector<std::string> sounds = TableHints::sound_names();
    std::unique_ptr<TableSource> robots;
    std::unique_ptr<TableSource> sprite_models;
    if (assets != nullptr) {
        robots = assets->robot_table(models, sounds);
        sprite_models = assets->sprite_model_table();
    }
    std::vector<std::unique_ptr<TableSource>> sources = TableHints::sources(
        models, sounds, std::move(robots), std::move(sprite_models));
    sources.push_back(std::make_unique<SoundSettingsSource>());

    table_names_.clear();
    table_names_.reserve(sources.size());
    for (const std::unique_ptr<TableSource>& source : sources) {
        table_names_.push_back(source->name());
    }

    tables_ = std::make_unique<TablesWindow>(
        std::move(sources),
        [this]() -> retroeng::editor::UndoStack& { return session_.history(); },
        [this]() -> std::optional<std::string> { return save_slot_.folder(); });
    tables_->shown = [this] { show_tables_ = true; };
    tables_->saved = [this] { mods_.mount_save_mod(); };
    tables_->register_commands(commands_);
    effects_.make(*tables_);

    // The grid's robot types reach the shown level before File > Save.
    unsaved_robots_ = std::make_unique<UnsavedRobots>(*tables_);
    unsaved_robots_->changed = [this] { robots_changed(); };
}

void EditorTables::frame(const retroeng::Vec2& at, const retroeng::Vec2& size,
                         AssetsHost* assets) {
    // The C# TablesFrame draws only once AssetsFor made the window; a data set
    // whose assets are not available still gets the tables here.
    if (show_tables_ && tables_ == nullptr) {
        make(assets);
    }
    if (!show_tables_ || tables_ == nullptr) {
        return;
    }

    layout_.panel_at(at, size);
    tables_->draw(show_tables_);
}

}  // namespace skynet::editor
