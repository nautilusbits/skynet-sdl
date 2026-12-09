#include "editor/mcp_terrain_tools.h"

#include <algorithm>
#include <charconv>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>

#include "retroeng/core/json.h"
#include "retroeng/core/math.h"
#include "retroeng/editor/mcp_result.h"
#include "editor/level_terrain.h"
#include "editor/mcp_args.h"
#include "editor/mcp_calls.h"
#include "editor/mcp_registrar.h"
#include "editor/mcp_text.h"
#include "editor/shown_level.h"
#include "editor/terrain_brush.h"
#include "editor/terrain_mode.h"
#include "editor/terrain_mode_brush.h"
#include "editor/terrain_mode_view.h"
#include "editor/terrain_tools.h"

namespace skynet::editor {

namespace {

using mcp_args::integer;
using mcp_args::opt_float;
using mcp_args::opt_int;
using mcp_args::opt_text;
using mcp_args::real;
using mcp_args::text;
using mcp_text::lower_ascii;
using retroeng::JsonItem;
using retroeng::editor::McpResult;

// A float as C#'s interpolation writes it: the shortest form that reads back.
std::string real_text(float value) {
    char text[64];
    const std::to_chars_result written =
        std::to_chars(text, text + sizeof(text), value);
    return std::string(text, written.ptr);
}

std::optional<TerrainTool> parse_terrain_tool(std::string_view text) {
    const std::string name = lower_ascii(std::string(text));
    if (name == "raise")
        return TerrainTool::Raise;
    if (name == "lower")
        return TerrainTool::Lower;
    if (name == "smooth")
        return TerrainTool::Smooth;
    if (name == "flatten")
        return TerrainTool::Flatten;
    if (name == "noise")
        return TerrainTool::Noise;
    if (name == "paint")
        return TerrainTool::Paint;
    if (name == "turn")
        return TerrainTool::Turn;
    return std::nullopt;
}

std::optional<BrushFalloff> parse_falloff(std::string_view text) {
    const std::string name = lower_ascii(std::string(text));
    if (name == "constant")
        return BrushFalloff::Constant;
    if (name == "linear")
        return BrushFalloff::Linear;
    if (name == "smooth")
        return BrushFalloff::Smooth;
    if (name == "sphere")
        return BrushFalloff::Sphere;
    return std::nullopt;
}

}  // namespace

McpTerrainTools::McpTerrainTools(ShownLevel& shown, LevelTerrain& terrain,
                                 TerrainTools& terrain_tools, McpCalls& calls)
    : shown_(shown),
      terrain_(terrain),
      terrain_tools_(terrain_tools),
      calls_(calls) {}

void McpTerrainTools::add_to(McpRegistrar& to) {
    to.tool(
        "terrain_brush",
        "One stroke of the Terrain mode's brush on the shown outdoor level "
        "at world x, z (a press held for dabs frames): one undo step.",
        {{"tool", "string",
          "raise, lower, smooth, flatten, noise, paint or turn", true},
         {"x", "number", "world x", true},
         {"z", "number", "world z", true},
         {"radius", "number", "world units (default the brush's)", false},
         {"strength", "number", "0..1 (default the brush's)", false},
         {"falloff", "string", "constant, linear, smooth or sphere", false},
         {"height", "number", "flatten's height", false},
         {"tile", "integer", "paint's layer-2 byte (tile + quarter turns << 6)",
          false},
         {"dabs", "integer", "frames the press is held (default 10)", false},
         {"instance", "string",
          "the mission instance (default the shown one; another is shown "
          "first)",
          false}},
        [this](const JsonItem& a) { return brush(a); });

    to.tool(
        "terrain_generate",
        "Generate terrain (the Terrain panel's): a new height field for the "
        "shown outdoor level, applied as one undo step.",
        {{"seed", "integer", "the noise seed", true},
         {"roughness", "number", "0..1", false},
         {"lowest", "number", "lowest height", false},
         {"highest", "number", "highest height", false},
         {"instance", "string",
          "the mission instance (default the shown one; another is shown "
          "first)",
          false}},
        [this](const JsonItem& a) { return generate(a); });
}

McpResult McpTerrainTools::brush(const JsonItem& a) {
    // The terrain first, as C# does: its error wins over a bad brush.
    TerrainModel& model = terrain_model(a);
    SculptBrush brush = terrain_tools_.brush();
    const std::string tool_text = lower_ascii(text(a, "tool"));
    const std::optional<TerrainTool> tool = parse_terrain_tool(tool_text);
    if (!tool) {
        throw std::runtime_error(
            "tool " + tool_text +
            ": raise, lower, smooth, flatten, noise, paint or turn");
    }
    brush.tool = *tool;
    if (const std::optional<float> radius = opt_float(a, "radius")) {
        brush.radius = std::clamp(*radius, SculptBrush::min_radius,
                                  SculptBrush::max_radius);
    }
    if (const std::optional<float> strength = opt_float(a, "strength")) {
        brush.strength = std::clamp(*strength, 0.0f, 1.0f);
    }
    if (const std::optional<std::string> falloff = opt_text(a, "falloff")) {
        const std::optional<BrushFalloff> parsed = parse_falloff(*falloff);
        if (!parsed) {
            throw std::runtime_error("falloff " + *falloff +
                                     ": constant, linear, smooth or sphere");
        }
        brush.falloff = *parsed;
    }
    if (const std::optional<float> height = opt_float(a, "height")) {
        brush.target = *height;
    }
    if (const std::optional<int> tile = opt_int(a, "tile")) {
        brush.tile = *tile;
    }

    const float x = real(a, "x");
    const float z = real(a, "z");
    if (BrushMath::cell_at(model, x, z).first < 0) {
        throw std::runtime_error(real_text(x) + ", " + real_text(z) +
                                 " is off the terrain");
    }
    const retroeng::Vec3 hit{x, BrushMath::height_at(model, x, z), z};
    // A press held for dabs frames, then let go: the stroke's dabs are
    // one undo step.
    const int dabs = std::clamp(opt_int(a, "dabs").value_or(10), 1, 600);
    return calls_.edited([&brush, &model, hit, dabs, x, z]() {
        BrushInput input;
        input.hit = hit;
        input.left = true;
        // A brush call's dabs are this far apart in time (the view's
        // frames).
        const float step = 1.0f / 30.0f;
        for (int i = 0; i < dabs; ++i) {
            brush.frame(model, input, step);
        }
        input.left = false;
        brush.frame(model, input, step);
        JsonItem item = JsonItem::new_object();
        item.add("height", static_cast<int>(BrushMath::height_at(model, x, z)));
        return item;
    });
}

McpResult McpTerrainTools::generate(const JsonItem& a) {
    (void)terrain_model(a);
    GenerateSettings settings = terrain_tools_.generate();
    settings.seed = integer(a, "seed");
    if (const std::optional<float> roughness = opt_float(a, "roughness")) {
        settings.roughness = std::clamp(*roughness, 0.0f, 1.0f);
    }
    if (const std::optional<float> lowest = opt_float(a, "lowest")) {
        settings.min_height = *lowest;
    }
    if (const std::optional<float> highest = opt_float(a, "highest")) {
        settings.max_height = *highest;
    }
    TerrainActions& actions = terrain_tools_.actions();
    if (!actions.generate(settings)) {
        return McpResult::error("Generate: " + (actions.error()
                                                    ? *actions.error()
                                                    : std::string()));
    }
    return calls_.edited([&actions]() {
        return McpCalls::said(actions.apply_pending() ? "Generated and applied"
                                                      : "Nothing pending");
    });
}

TerrainModel& McpTerrainTools::terrain_model(const JsonItem& a) {
    (void)calls_.layer(a);
    TerrainModeView* const view = terrain_.view(TerrainModelUse::Create);
    if (view == nullptr) {
        throw std::runtime_error(shown_.instance().value_or(std::string()) +
                                 " has no terrain (an outdoor level has one)");
    }
    return view->model();
}

}  // namespace skynet::editor
