#include "editor/robot_type_section.h"

#include <algorithm>
#include <cstddef>
#include <cstdio>
#include <optional>
#include <utility>
#include <variant>

#include <imgui.h>

#include "retroeng/core/log.h"
#include "assets/mods/map_layer.h"
#include "editor/detail_widgets.h"
#include "editor/editor_session.h"
#include "editor/editor_tables.h"
#include "editor/editor_world.h"
#include "editor/entity_details.h"
#include "editor/panel_units.h"
#include "editor/help_tips.h"
#include "editor/robot_table_source.h"
#include "editor/robot_type_edits.h"
#include "editor/tables_window.h"

namespace skynet::editor {

namespace {

constexpr float value_speed = 1.0f;

/// The robot columns that hold DOS angles (turn: per second), shown in
/// degrees.
PanelUnit angle_unit(const std::string& key) {
    const bool angle = key == "turn" || key == "angleMin" || key == "angleMax";
    return angle ? PanelUnit::Degrees : PanelUnit::Plain;
}

long long whole_of(const CellValue& value) {
    if (const long long* number = std::get_if<long long>(&value)) {
        return *number;
    }
    if (const double* real = std::get_if<double>(&value)) {
        return static_cast<long long>(*real);
    }
    return 0;
}

}  // namespace

RobotTypeSection::RobotTypeSection(EditorSession& session, EditorTables& tables,
                                   DetailWidgets& widgets)
    : session_(session), tables_(tables), widgets_(widgets) {}

void RobotTypeSection::draw(const std::string& layer,
                            const std::vector<formats::MapEntity>& entities,
                            TableGrid* grid) {
    if (grid == nullptr) {
        ImGui::TextDisabled("%s",
                            "The robots table does not read (see the log).");
        return;
    }

    std::vector<int> types;
    for (const formats::MapEntity& entity : entities) {
        if (std::find(types.begin(), types.end(), entity.enemy_type) ==
            types.end()) {
            types.push_back(entity.enemy_type);
        }
    }
    if (types.size() != std::size_t{1}) {
        ImGui::TextDisabled("%s",
                            "The robots selected are of different types.");
        return;
    }

    const int type = types.front();
    const std::string name = RobotTypeEdits::name(*grid, type);
    const std::string header =
        "Robot type - affects every " + name + "###robotType";
    if (!ImGui::CollapsingHeader(header.c_str(),
                                 ImGuiTreeNodeFlags_DefaultOpen)) {
        return;
    }

    const formats::MapFile& map = session_.doc()->map(layer);
    int users = 0;
    for (const formats::MapEntity& entity : map.entities()) {
        if (EditorWorld::kind_of(entity) == EntityKind::Robot &&
            entity.enemy_type == type) {
            ++users;
        }
    }
    ImGui::TextDisabled(
        "%s", ("type " + std::to_string(type) + ", " + std::to_string(users) +
               " on this map; saved as robots/*.json in your mod")
                  .c_str());
    help_tips::item(HelpPanel::RobotType, "users");
    const Row* row = grid->row(RobotTypeEdits::key(type));
    if (row == nullptr) {
        ImGui::TextDisabled("%s", "The type is not in the table.");
        return;
    }

    if (ImGui::BeginTable(
            "##robotTypeRows", 2,
            ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_Resizable)) {
        for (const std::string& key : RobotTypeEdits::shown()) {
            const int column = RobotTypeEdits::column(*grid, key);
            if (column < 0) {
                continue;
            }

            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            // The column's plain label (its JSON key in the tooltip's help).
            const ItemHelp* help = help_texts::find(HelpPanel::RobotType, key);
            const std::string name = help != nullptr ? help->label : key;
            const std::string label =
                grid->cell_changed(*row, column) ? name + " *" : name;
            ImGui::TextUnformatted(label.c_str());
            help_tips::item(HelpPanel::RobotType, help);
            ImGui::TableSetColumnIndex(1);
            ImGui::SetNextItemWidth(-1.0f);
            ImGui::PushID(key.c_str());
            cell(*grid, type, grid->columns()[static_cast<std::size_t>(column)],
                 (*row)[static_cast<std::size_t>(column)]);
            help_tips::item(HelpPanel::RobotType, help);
            ImGui::PopID();
        }

        ImGui::EndTable();
    }

    buttons(layer, entities, *grid, type);
}

void RobotTypeSection::buttons(const std::string& layer,
                               const std::vector<formats::MapEntity>& entities,
                               TableGrid& grid, int type) {
    if (entities.size() == std::size_t{1} && ImGui::Button("Make unique")) {
        const int key = entities.front().file_offset;
        try {
            const int made =
                RobotTypeEdits::make_unique(*session_.doc(), grid, layer, key);
            retroeng::Log::info(
                "Edit",
                "@" + std::to_string(key) + ": robot type " +
                    std::to_string(made) + ", a copy of " +
                    std::to_string(type) +
                    ": its edits affect this robot only (File > Save writes it)");
        } catch (const mods::MapLayerException& e) {
            retroeng::Log::warn("Edit", e.what());
        }
    }

    if (entities.size() == std::size_t{1}) {
        help_tips::item(HelpPanel::RobotType, "Make unique");
    }

    ImGui::SameLine();
    if (ImGui::Button("Open in Tables") && tables_.window() != nullptr) {
        tables_.window()->show(RobotTableSource::table_name,
                               RobotTypeEdits::key(type));
    }
    help_tips::item(HelpPanel::RobotType, "Open in Tables");
}

void RobotTypeSection::cell(TableGrid& grid, int type, const GridColumn& column,
                            const CellValue& cell) {
    const std::string id = "robot." + column.key;
    switch (column.kind) {
        case CellKind::Choice: {
            std::vector<DetailChoice> choices;
            choices.reserve(column.choices.size());
            std::optional<int> current;
            for (std::size_t i = 0; i < column.choices.size(); ++i) {
                choices.push_back(
                    DetailChoice{static_cast<int>(i), column.choices[i].label});
                if (!current &&
                    TableGrid::same(column.choices[i].value, cell)) {
                    current = static_cast<int>(i);
                }
            }
            if (const std::optional<int> picked =
                    widgets_.combo(column.label(cell), choices, current)) {
                retroeng::Log::info(
                    "Edit",
                    RobotTypeEdits::set(
                        grid, session_.history(), type, column.key,
                        column.choices[static_cast<std::size_t>(*picked)]
                            .value));
            }
            return;
        }
        case CellKind::Text: {
            std::string text;
            if (widgets_.text && widgets_.text->first == id) {
                text = widgets_.text->second;
            } else if (const std::string* value =
                           std::get_if<std::string>(&cell)) {
                text = *value;
            }

            char buffer[128];
            std::snprintf(buffer, sizeof buffer, "%s", text.c_str());
            if (ImGui::InputText("##t", buffer, sizeof buffer)) {
                widgets_.text = std::make_pair(id, std::string(buffer));
            }

            if (ImGui::IsItemDeactivatedAfterEdit()) {
                widgets_.text.reset();
                retroeng::Log::info(
                    "Edit", RobotTypeEdits::set(
                                grid, session_.history(), type, column.key,
                                CellValue{std::string(buffer)}));
            }
            return;
        }
        default: {
            int value = 0;
            if (widgets_.edit && widgets_.edit->first == id) {
                value = widgets_.edit->second;
            } else {
                value = static_cast<int>(whole_of(cell));
            }

            // Angles in degrees, stored in DOS units: a drag that rounds
            // back to the value is no edit.
            if (angle_unit(column.key) == PanelUnit::Plain) {
                if (ImGui::DragInt("##n", &value, value_speed)) {
                    widgets_.edit = std::make_pair(id, value);
                }
            } else {
                float shown = static_cast<float>(
                    panel_units::shown(PanelUnit::Degrees, value));
                if (ImGui::DragFloat("##n", &shown, value_speed, 0.0f, 0.0f,
                                     "%.1f deg",
                                     ImGuiSliderFlags_NoRoundToFormat)) {
                    if (const std::optional<int> stored = panel_units::edited(
                            PanelUnit::Degrees, value, shown)) {
                        widgets_.edit = std::make_pair(id, *stored);
                    }
                }
            }

            if (!ImGui::IsItemDeactivatedAfterEdit()) {
                return;
            }
            const std::optional<int> edited =
                widgets_.edit && widgets_.edit->first == id
                    ? std::optional<int>(widgets_.edit->second)
                    : std::nullopt;
            widgets_.edit.reset();
            if (!edited || *edited == static_cast<int>(whole_of(cell))) {
                return;
            }
            retroeng::Log::info(
                "Edit", RobotTypeEdits::set(
                            grid, session_.history(), type, column.key,
                            CellValue{static_cast<long long>(*edited)}));
            return;
        }
    }
}

}  // namespace skynet::editor
