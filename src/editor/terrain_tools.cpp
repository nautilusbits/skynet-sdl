#include "editor/terrain_tools.h"

#include <cstdio>
#include <string>
#include <unordered_map>

#include <SDL3/SDL.h>
#include <imgui.h>

#include "retroeng/core/command_args.h"
#include "retroeng/core/command_registry.h"
#include "retroeng/editor/picking.h"
#include "editor/help_tips.h"
#include "editor/level_terrain.h"
#include "editor/terrain_brush.h"
#include "editor/terrain_mode_view.h"
#include "editor/view_picker.h"
#include "editor/viewport.h"

namespace skynet::editor {

namespace {

const char* const falloff_names[] = {"Constant", "Linear", "Smooth", "Sphere"};

const char* const tool_names[] = {"Raise", "Lower", "Smooth", "Flatten",
                                  "Noise", "Paint", "Turn"};

const char* tool_name(TerrainTool tool) {
    return tool_names[static_cast<int>(tool)];
}

bool ends_with_png(std::string text) {
    for (char& c : text) {
        if (c >= 'A' && c <= 'Z') {
            c = static_cast<char>(c - 'A' + 'a');
        }
    }
    return text.size() >= 4 && text.compare(text.size() - 4, 4, ".png") == 0;
}

}  // namespace

TerrainTools::TerrainTools(LevelTerrain& terrain, ViewPicker& picker,
                           Viewport& viewport)
    : terrain_(terrain), picker_(picker), viewport_(viewport) {}

void TerrainTools::set_mode(bool on) {
    if (!on) {
        if (TerrainModeView* view = terrain_.view(TerrainModelUse::Existing)) {
            brush_.end(view->model());
        }
    }

    terrain_mode_ = on;
    terrain_hit_.reset();
}

bool TerrainTools::input(float dt) {
    TerrainModeView* view = terrain_.view(
        terrain_mode_ ? TerrainModelUse::Create : TerrainModelUse::Existing);
    if (view != nullptr) {
        view->update();
        if (view->active()) {
            terrain_.mark_edited(view->model());
        }
    }

    terrain_.refresh_ground(view);

    if (!terrain_mode_) {
        return false;
    }

    const SDL_MouseButtonFlags buttons = SDL_GetMouseState(nullptr, nullptr);
    float x = 0.0f;
    float y = 0.0f;
    if (terrain_cursor_) {
        x = terrain_cursor_->x;
        y = terrain_cursor_->y;
    } else {
        const retroeng::Vec2 mouse = viewport_.mouse();
        x = mouse.x;
        y = mouse.y;
    }
    const bool left = (buttons & SDL_BUTTON_LMASK) != 0;
    const bool looking = (buttons & SDL_BUTTON_RMASK) != 0;

    // A press on a panel is the panel's until released (a slider dragged out
    // does not paint).
    terrain_blocked_ = left && (terrain_blocked_ ||
                                (!viewport_.hovered() && !brush_.stroking()));
    if (view == nullptr) {
        terrain_hit_.reset();
        return true;
    }

    const retroeng::editor::PickRay ray = picker_.ray_at(retroeng::Vec2{x, y});
    if (looking || (!viewport_.hovered() && !brush_.stroking())) {
        terrain_hit_.reset();
    } else {
        terrain_hit_ =
            BrushMath::raycast(view->model(), ray.origin, ray.direction);
    }

    ImGuiIO& io = ImGui::GetIO();
    brush_.frame(view->model(),
                 BrushInput{terrain_hit_, left && !terrain_blocked_ && !looking,
                            io.KeyShift, io.KeyCtrl},
                 dt);
    return true;
}

void TerrainTools::draw() {
    TerrainModeView* view = terrain_.view(TerrainModelUse::Existing);
    if (view == nullptr) {
        return;
    }

    view->draw();
    if (terrain_mode_ && terrain_hit_) {
        view->draw_ring(*terrain_hit_, brush_.radius, brush_.falloff);
    }
}

void TerrainTools::toolbar() {
    ImGui::Separator();
    bool on = terrain_mode_;
    if (ImGui::Checkbox("Terrain (Shift+2)", &on)) {
        set_mode(on);
    }
    help_tips::item(HelpPanel::Toolbar, "Terrain (Shift+2)");
}

void TerrainTools::keys() {
    if (!viewport_.keys() || ImGui::GetIO().KeyCtrl ||
        (SDL_GetMouseState(nullptr, nullptr) & SDL_BUTTON_RMASK) != 0) {
        return;
    }

    ImGuiIO& io = ImGui::GetIO();
    if (io.KeyShift && ImGui::IsKeyPressed(ImGuiKey_2, false)) {
        set_mode(true);
    } else if (io.KeyShift && ImGui::IsKeyPressed(ImGuiKey_1, false)) {
        set_mode(false);
    } else if (terrain_mode_ &&
               ImGui::IsKeyPressed(ImGuiKey_RightBracket, false)) {
        brush_.grow();
    } else if (terrain_mode_ &&
               ImGui::IsKeyPressed(ImGuiKey_LeftBracket, false)) {
        brush_.shrink();
    }
}

TerrainActions& TerrainTools::actions() {
    if (!terrain_actions_) {
        terrain_actions_ =
            std::make_unique<TerrainActions>([this]() -> TerrainModel* {
                TerrainModeView* view = terrain_.view(TerrainModelUse::Create);
                return view != nullptr ? &view->model() : nullptr;
            });
    }
    return *terrain_actions_;
}

void TerrainTools::register_commands(
    retroeng::commands::CommandRegistry& commands) {
    static const std::unordered_map<std::string, TerrainTool> tools{
        {"raise", TerrainTool::Raise},   {"lower", TerrainTool::Lower},
        {"smooth", TerrainTool::Smooth}, {"flatten", TerrainTool::Flatten},
        {"noise", TerrainTool::Noise},   {"paint", TerrainTool::Paint},
        {"turn", TerrainTool::Turn},
    };
    static const std::unordered_map<std::string, BrushFalloff> falloffs{
        {"constant", BrushFalloff::Constant},
        {"linear", BrushFalloff::Linear},
        {"smooth", BrushFalloff::Smooth},
        {"sphere", BrushFalloff::Sphere},
    };

    commands.add(
        "terrain.mode", "terrain.mode [on|off]",
        [this](const retroeng::commands::CommandArgs& args) -> std::string {
            set_mode(args.switch_value(0, terrain_mode_));
            return terrain_mode_ ? "Terrain mode" : "Select mode";
        },
        "the Terrain mode on or off (Shift+2 / Shift+1)");
    commands.add(
        "terrain.tool",
        "terrain.tool <raise|lower|smooth|flatten|noise|paint|flip>",
        [this](const retroeng::commands::CommandArgs& args) -> std::string {
            brush_.tool = args.choice(0, tools);
            return std::string("Tool ") + tool_name(brush_.tool);
        },
        "picks the terrain tool");
    commands.add(
        "terrain.brush",
        "terrain.brush <radius> [strength] [constant|linear|smooth|sphere]",
        [this](const retroeng::commands::CommandArgs& args) -> std::string {
            brush_.radius = args.float_value(0, SculptBrush::min_radius,
                                             SculptBrush::max_radius);
            brush_.strength =
                args.optional_float(1, 0.0f, 1.0f).value_or(brush_.strength);
            if (args.optional_word(2)) {
                brush_.falloff = args.choice(2, falloffs);
            }
            char line[160];
            std::snprintf(line, sizeof line, "Brush %.0f / %g / %s",
                          brush_.radius, brush_.strength,
                          falloff_names[static_cast<int>(brush_.falloff)]);
            return line;
        },
        "sets the brush radius (world units), strength (0..1) and falloff");
    commands.add(
        "terrain.cursor", "terrain.cursor <x> <y>",
        [this](const retroeng::commands::CommandArgs& args) -> std::string {
            terrain_cursor_ =
                retroeng::Vec2{args.float_value(0), args.float_value(1)};
            char line[96];
            std::snprintf(line, sizeof line, "Terrain pointer at (%.4g, %.4g)",
                          terrain_cursor_->x, terrain_cursor_->y);
            return line;
        },
        "puts the brush's pointer at a pixel of the view (scripted runs)");
    commands.add(
        "terrain.import", "terrain.import <png|gltf>",
        [this](const retroeng::commands::CommandArgs& args) -> std::string {
            const std::string path = args.rest(0);
            const bool ok = ends_with_png(path) ? actions().import_png(path)
                                                : actions().import_mesh(path);
            if (ok) {
                return path + ": preview ready (terrain.apply)";
            }
            return path + ": " + actions().error().value_or("");
        },
        "reads a heightmap PNG or a glTF mesh as a pending field");
    commands.add(
        "terrain.export", "terrain.export <png>",
        [this](const retroeng::commands::CommandArgs& args) -> std::string {
            const std::string path = args.rest(0);
            return actions().export_png(path)
                       ? "Heightmap written to " + path
                       : path + ": " + actions().error().value_or("");
        },
        "writes the shown terrain's heights as a grayscale PNG");
    commands.add(
        "terrain.generate",
        "terrain.generate <seed> [roughness] [lowest] [highest]",
        [this](const retroeng::commands::CommandArgs& args) -> std::string {
            generate_ = GenerateSettings{
                args.int_value(0),
                args.optional_float(1, 0.0f, 1.0f)
                    .value_or(generate_.roughness),
                args.optional_float(2).value_or(generate_.min_height),
                args.optional_float(3).value_or(generate_.max_height)};
            return actions().generate(generate_)
                       ? "Generated: preview ready (terrain.apply)"
                       : "Generate: " + actions().error().value_or("");
        },
        "generates a pending field");
    commands.add(
        "terrain.apply", "terrain.apply",
        [this](const retroeng::commands::CommandArgs&) -> std::string {
            return actions().apply_pending() ? "Applied" : "Nothing pending";
        },
        "puts the pending field on the terrain (one undo step)");
}

}  // namespace skynet::editor
