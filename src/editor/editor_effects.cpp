#include "editor/editor_effects.h"

#include <algorithm>
#include <string>

#include <imgui.h>

#include "retroeng/core/command_registry.h"
#include "retroeng/core/math.h"
#include "retroeng/editor/undo_stack.h"
#include "data/table_rows.h"
#include "editor/editor_session.h"
#include "editor/editor_window.h"
#include "editor/effect_stage.h"
#include "editor/effects_window.h"
#include "editor/mod_mounts.h"
#include "editor/table_grid.h"
#include "editor/tables_window.h"
#include "render/enhanced/effect_table.h"

namespace skynet::editor {

namespace {

// The Effects window's first size at most.
constexpr float effects_width = 640.0f;
constexpr float effects_height = 600.0f;
constexpr float effects_min_width = 400.0f;

}  // namespace

EditorEffects::EditorEffects(EditorSession& session, EditorWindow& window,
                             ModMounts& mods,
                             retroeng::commands::CommandRegistry& commands)
    : session_(session), window_(window), mods_(mods), commands_(commands) {}

EditorEffects::~EditorEffects() {
    release();
}

// The window over the Tables window's effects grid; its effect.* commands
// registered.
void EditorEffects::make(TablesWindow& tables) {
    if (window_.renderer() == nullptr) {
        return;
    }

    effect_stage_ = std::make_unique<EffectStage>(*window_.renderer());
    effects_window_ = std::make_unique<EffectsWindow>(
        [&tables]() -> TableGrid* {
            return tables.grid(data::table_names::effects);
        },
        [this]() -> retroeng::editor::UndoStack& {
            return session_.history();
        });
    effects_window_->stage = effect_stage_.get();
    effects_window_->reads = [](const std::string& key) {
        return enhanced::EffectTable::reads(key);
    };
    effects_window_->shown = [this] { show_effects_window_ = true; };
    effects_window_->saved = [this] { mods_.mount_save_mod(); };
    effects_window_->register_commands(commands_);
}

void EditorEffects::frame(const retroeng::Vec2& at, float width, float height,
                          TablesWindow* tables) {
    // A data set switch releases the window (release_effects); the Tables
    // window's grid makes it again, as TablesFrame does for the tables.
    if (effects_window_ == nullptr && tables != nullptr) {
        make(*tables);
    }
    if (!show_effects_window_ || effects_window_ == nullptr) {
        return;
    }

    const ImGuiViewport* main = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(ImVec2{main->Pos.x + at.x, main->Pos.y + at.y},
                            ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(
        ImVec2{std::clamp(width, effects_min_width, effects_width),
               std::min(height, effects_height)},
        ImGuiCond_FirstUseEver);
    effects_window_->draw(show_effects_window_);
}

// The preview into the frame (before Present): the window's own view target.
void EditorEffects::render() {
    if (show_effects_window_ && effect_stage_ != nullptr) {
        effect_stage_->render();
    }
}

void EditorEffects::release() {
    effects_window_.reset();
    effect_stage_.reset();
}

}  // namespace skynet::editor
