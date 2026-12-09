#include "editor/terrain_panel.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <optional>
#include <utility>

#include <imgui.h>

#include "retroeng/core/log.h"
#include "retroeng/core/math.h"
#include "retroeng/editor/asset_preview.h"
#include "editor/editor_layout.h"
#include "editor/editor_session.h"
#include "editor/editor_window.h"
#include "editor/help_tips.h"
#include "editor/level_terrain.h"
#include "editor/shown_level.h"
#include "editor/terrain_brush.h"
#include "editor/terrain_mode.h"
#include "editor/terrain_mode_brush.h"
#include "editor/terrain_mode_view.h"
#include "editor/terrain_tools.h"
#include "formats/palette.h"
#include "formats/texture_bank.h"
#include "render/level.h"
#include "world/terrain.h"

namespace skynet::editor {

namespace {

// The C# constants.
constexpr float tile_thumb = 40.0f;
constexpr float preview_side = 160.0f;
const char* const tile_turns[] = {"0", "90", "180", "270"};
const char* const falloff_names[] = {"Constant", "Linear", "Smooth", "Sphere"};

const char* const tool_names[] = {"Raise", "Lower", "Smooth", "Flatten",
                                  "Noise", "Paint", "Turn"};

}  // namespace

TerrainPanel::TerrainPanel(EditorSession& session, ShownLevel& shown,
                           EditorWindow& window, EditorLayout& layout,
                           LevelTerrain& terrain, TerrainTools& terrain_tools)
    : session_(session),
      shown_(shown),
      window_(window),
      layout_(layout),
      terrain_(terrain),
      terrain_tools_(terrain_tools) {}

void TerrainPanel::draw(const retroeng::Vec2& at, const retroeng::Vec2& size) {
    if (!terrain_tools_.on()) {
        return;
    }

    layout_.panel_at(at, size);
    bool open = true;
    if (ImGui::Begin("Terrain", &open)) {
        help_tips::window(HelpPanel::Terrain);
        TerrainModeView* view = terrain_.view(TerrainModelUse::Create);
        if (view == nullptr) {
            ImGui::TextDisabled(
                "%s", shown_.level() && shown_.level()->wld() != nullptr
                          ? "No terrain model for this level."
                          : "Show an outdoor level to edit its terrain.");
        } else {
            tool_rows();
            brush_rows();
            ImGui::Separator();
            file_rows();
            pending_rows();
            ImGui::Separator();
            char line[160];
            std::snprintf(line, sizeof line,
                          "[ ] radius, Shift invert, Ctrl+click pick. "
                          "Chunks rebuilt: %d",
                          view->rebuilt());
            ImGui::TextDisabled("%s", line);
            help_tips::item(HelpPanel::Terrain, "keys");
        }
    }

    ImGui::End();
    if (!open) {
        terrain_tools_.set_mode(false);
    }

    generate_window();
}

void TerrainPanel::tool_rows() {
    constexpr int count =
        static_cast<int>(sizeof(tool_names) / sizeof(tool_names[0]));
    ImGui::PushID("tools");
    for (int i = 0; i < count; ++i) {
        const TerrainTool tool = static_cast<TerrainTool>(i);
        if (i % 4 != 0) {
            ImGui::SameLine();
        }

        if (ImGui::RadioButton(tool_names[i],
                               terrain_tools_.brush().tool == tool)) {
            terrain_tools_.brush().tool = tool;
        }
        help_tips::item(HelpPanel::Terrain, tool_names[i]);
    }
    ImGui::PopID();
}

void TerrainPanel::brush_rows() {
    float radius = terrain_tools_.brush().radius;
    if (ImGui::SliderFloat("Radius", &radius, SculptBrush::min_radius,
                           SculptBrush::max_radius, "%.0f",
                           ImGuiSliderFlags_Logarithmic)) {
        terrain_tools_.brush().radius = radius;
    }

    float strength = terrain_tools_.brush().strength;
    if (ImGui::SliderFloat("Strength", &strength, 0.0f, 1.0f, "%.2f")) {
        terrain_tools_.brush().strength = strength;
    }

    int falloff = static_cast<int>(terrain_tools_.brush().falloff);
    if (ImGui::Combo("Falloff", &falloff, falloff_names,
                     static_cast<int>(sizeof(falloff_names) /
                                      sizeof(falloff_names[0])))) {
        terrain_tools_.brush().falloff = static_cast<BrushFalloff>(falloff);
    }
    help_tips::item(HelpPanel::Terrain, "Falloff");

    if (terrain_tools_.brush().tool == TerrainTool::Flatten) {
        float target = terrain_tools_.brush().target;
        if (ImGui::DragFloat("Height", &target, 8.0f, 0.0f, 0.0f, "%.0f")) {
            terrain_tools_.brush().target = target;
        }
    }

    if (terrain_tools_.brush().tool == TerrainTool::Paint) {
        tile_palette();
    }
}

void TerrainPanel::tile_palette() {
    int turn = terrain_tools_.brush().tile >> 6;
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 5.0f);
    if (ImGui::Combo(
            "Tile rotation", &turn, tile_turns,
            static_cast<int>(sizeof(tile_turns) / sizeof(tile_turns[0])))) {
        terrain_tools_.brush().tile =
            (terrain_tools_.brush().tile & 0x3F) | (turn << 6);
    }
    help_tips::item(HelpPanel::Terrain, "tile rotation");

    const float spacing = ImGui::GetStyle().ItemSpacing.x;
    const int per_row =
        std::max(1, static_cast<int>(ImGui::GetContentRegionAvail().x /
                                     (tile_thumb + spacing)));
    const std::vector<TileThumb>& thumbs = tile_thumbs();
    int n = 0;
    for (const TileThumb& thumb : thumbs) {
        if (n++ % per_row != 0) {
            ImGui::SameLine();
        }

        const bool selected =
            (terrain_tools_.brush().tile & 0x3F) == thumb.tile;
        const ImVec2 at = ImGui::GetCursorScreenPos();
        retroeng::editor::AssetPreview::image(
            thumb.image, thumb.width, thumb.height,
            retroeng::Vec2{tile_thumb, tile_thumb});
        if (ImGui::IsItemClicked()) {
            terrain_tools_.brush().tile =
                (terrain_tools_.brush().tile & 0xC0) | thumb.tile;
        }

        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("Tile %d: click to paint with it", thumb.tile);
        }

        if (selected) {
            ImGui::GetWindowDrawList()->AddRect(
                at, ImVec2{at.x + tile_thumb, at.y + tile_thumb},
                IM_COL32(0x33, 0xDD, 0xFF, 0xFF), 0.0f, 0, 2.0f);
        }
    }
}

const std::vector<TerrainPanel::TileThumb>& TerrainPanel::tile_thumbs() {
    if (tile_thumbs_of_ == shown_.level()) {
        return tile_thumbs_;
    }

    tile_thumbs_.clear();
    const formats::TextureBank* bank =
        shown_.level() != nullptr
            ? shown_.level()->textures().bank(Terrain::tile_bank)
            : nullptr;
    const std::optional<formats::Palette> palette =
        session_.data() != nullptr ? session_.data()->load_palette()
                                   : std::nullopt;
    if (bank != nullptr && palette) {
        const int records =
            std::min(static_cast<int>(bank->records().size()), 64);
        for (int t = 0; t < records; ++t) {
            const formats::TextureRecord& record =
                bank->records()[static_cast<std::size_t>(t)];
            if (record.is_empty()) {
                continue;
            }

            std::vector<std::uint8_t> rgba(
                static_cast<std::size_t>(record.width) *
                static_cast<std::size_t>(record.height) * 4);
            for (int i = 0; i < record.width * record.height; ++i) {
                const std::uint8_t index =
                    record.pixels[static_cast<std::size_t>(i)];
                const std::size_t at = static_cast<std::size_t>(i) * 4;
                rgba[at] = palette->r(index);
                rgba[at + 1] = palette->g(index);
                rgba[at + 2] = palette->b(index);
                rgba[at + 3] = 255;
            }

            // Scoped: released with the level.
            TileThumb thumb;
            thumb.tile = t;
            thumb.width = record.width;
            thumb.height = record.height;
            thumb.image = window_.renderer()->create_rgba_texture(
                record.width, record.height, rgba.data(), rgba.size());
            tile_thumbs_.push_back(thumb);
        }
    }

    tile_thumbs_of_ = shown_.level();
    return tile_thumbs_;
}

void TerrainPanel::file_rows() {
    if (ImGui::Button("Import heightmap PNG...")) {
        ask_file(true, "Import heightmap PNG", [this](const std::string& path) {
            terrain_tools_.actions().import_png(path);
        });
    }

    ImGui::SameLine();
    if (ImGui::Button("Export heightmap PNG...")) {
        ask_file(false, "Export heightmap PNG",
                 [this](const std::string& path) {
                     report(terrain_tools_.actions().export_png(path),
                            "Heightmap written to " + path);
                 });
    }

    if (ImGui::Button("Import mesh (glTF)...")) {
        ask_file(true, "Import mesh as heightmap",
                 [this](const std::string& path) {
                     terrain_tools_.actions().import_mesh(path);
                 });
    }

    ImGui::SameLine();
    if (ImGui::Button("Generate...")) {
        show_generate_ = true;
    }

    const std::optional<std::string>& error = terrain_tools_.actions().error();
    if (error) {
        ImGui::TextColored(ImVec4(1.0f, 0.4f, 0.4f, 1.0f), "%s",
                           error->c_str());
    }
}

void TerrainPanel::ask_file(
    bool open, const std::string& title,
    const std::function<void(const std::string&)>& picked) {
    retroeng::platform::Picked done =
        [picked](const std::optional<std::string>& path) {
            if (path) {
                picked(*path);
            }
        };
    if (open) {
        window_.dialogs().open_file(window_.window(), std::nullopt,
                                    std::move(done), title);
        return;
    }

    window_.dialogs().save_file(window_.window(), std::nullopt, std::move(done),
                                title);
}

void TerrainPanel::report(bool done, const std::string& line) {
    if (done) {
        retroeng::Log::info("Edit", line);
    }
}

void TerrainPanel::pending_rows() {
    const std::optional<HeightGrid>& pending =
        terrain_tools_.actions().pending();
    if (!pending) {
        return;
    }

    ImGui::Separator();
    ImGui::TextUnformatted(
        ("Preview: " + terrain_tools_.actions().pending_label().value_or(""))
            .c_str());
    const retroeng::render::TextureHandle image = pending_image(*pending);
    retroeng::editor::AssetPreview::image(
        image, pending->size, pending->size,
        retroeng::Vec2{preview_side, preview_side});
    if (ImGui::Button("Apply")) {
        terrain_tools_.actions().apply_pending();
    }

    ImGui::SameLine();
    if (ImGui::Button("Discard")) {
        terrain_tools_.actions().discard();
    }
}

retroeng::render::TextureHandle TerrainPanel::pending_image(
    const HeightGrid& grid) {
    if (grid.size <= 0 || grid.heights.empty()) {
        return retroeng::render::TextureHandle{};
    }

    if (pending_image_size_ == grid.size &&
        pending_image_heights_ == grid.heights && !pending_image_.is_none()) {
        return pending_image_;
    }

    if (!pending_image_.is_none()) {
        window_.renderer()->destroy(pending_image_);
        pending_image_ = retroeng::render::TextureHandle{};
    }

    const auto range =
        std::minmax_element(grid.heights.begin(), grid.heights.end());
    const float lo = *range.first;
    const float span = std::max(*range.second - lo, 1.0f);
    std::vector<std::uint8_t> rgba(grid.heights.size() * 4);
    for (std::size_t i = 0; i < grid.heights.size(); ++i) {
        const float level = (grid.heights[i] - lo) / span * 255.0f;
        const std::uint8_t grey =
            static_cast<std::uint8_t>(std::clamp(level, 0.0f, 255.0f));
        rgba[i * 4] = grey;
        rgba[i * 4 + 1] = grey;
        rgba[i * 4 + 2] = grey;
        rgba[i * 4 + 3] = 255;
    }

    pending_image_size_ = grid.size;
    pending_image_heights_ = grid.heights;
    pending_image_ = window_.renderer()->create_rgba_texture(
        grid.size, grid.size, rgba.data(), rgba.size(), false);
    return pending_image_;
}

void TerrainPanel::generate_window() {
    if (!show_generate_) {
        return;
    }

    ImGui::SetNextWindowSize(ImVec2(320.0f, 0.0f), ImGuiCond_FirstUseEver);
    bool open = show_generate_;
    if (ImGui::Begin("Generate terrain", &open, ImGuiWindowFlags_NoDocking)) {
        int seed = terrain_tools_.generate().seed;
        float roughness = terrain_tools_.generate().roughness;
        float lo = terrain_tools_.generate().min_height;
        float hi = terrain_tools_.generate().max_height;
        ImGui::InputInt("Seed", &seed);
        ImGui::SliderFloat("Roughness", &roughness, 0.0f, 1.0f, "%.2f");
        ImGui::DragFloat("Lowest", &lo, 8.0f, 0.0f, hi, "%.0f");
        ImGui::DragFloat("Highest", &hi, 8.0f, lo, 0.0f, "%.0f");
        terrain_tools_.generate() = GenerateSettings{seed, roughness, lo, hi};
        if (ImGui::Button("Preview")) {
            terrain_tools_.actions().generate(terrain_tools_.generate());
        }

        ImGui::SameLine();
        ImGui::TextDisabled("then Apply in the Terrain panel");
    }

    ImGui::End();
    show_generate_ = open;
}

void TerrainPanel::level_changed() {
    tile_thumbs_of_ = nullptr;
    tile_thumbs_.clear();
}

}  // namespace skynet::editor
