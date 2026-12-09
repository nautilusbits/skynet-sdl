#include "editor/details_panel.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <optional>
#include <utility>

#include <imgui.h>
#include <imgui_internal.h>

#include "retroeng/core/math.h"
#include "editor/detail_widgets.h"
#include "editor/editor_layout.h"
#include "editor/editor_panels.h"
#include "editor/editor_session.h"
#include "editor/editor_world.h"
#include "editor/help_tips.h"
#include "editor/model_section.h"
#include "editor/panel_units.h"
#include "editor/robot_type_section.h"
#include "editor/selection.h"
#include "editor/trigger_graph_panel.h"
#include "editor/trigger_section.h"

namespace skynet::editor {

namespace {

/// A linked exit's own map and arrival rows: its mission link (the Trigger
/// section's Exit part) says where it leads, edited there only.
constexpr std::array<const char*, 2> exit_rows{"map", "arrival set"};

constexpr float position_speed = 4.0f;
constexpr float value_speed = 1.0f;
constexpr float angle_speed = 1.0f;

}  // namespace

DetailsPanel::DetailsPanel(EditorSession& session, ShownLevel& shown,
                           Selection& selection, EditorLayout& layout,
                           EditorAssets& assets, DetailWidgets& widgets,
                           RobotTypeSection& robots, ModelSection& models,
                           TriggerGraphPanel& graph,
                           TriggerSection& triggers)
    : session_(session),
      selection_(selection),
      layout_(layout),
      widgets_(widgets),
      robots_(robots),
      models_(models),
      graph_(graph),
      triggers_(triggers),
      model_(session, shown, selection, assets) {}

void DetailsPanel::draw(const retroeng::Vec2& at, const retroeng::Vec2& size) {
    layout_.panel_at(at, size);
    if (reveal_trigger_) {
        ImGui::SetNextWindowFocus();
    }
    if (layout_.begin_panel(EditorPanel::Details)) {
        help_tips::window(HelpPanel::Details);
        if (session_.world() == nullptr || !selection_.primary()) {
            ImGui::TextDisabled(
                "%s", "Click an object in the view or the Outliner.");
        } else if (!content() &&
                   ImGui::BeginTable("props", 2,
                                     ImGuiTableFlags_RowBg |
                                         ImGuiTableFlags_BordersInnerV |
                                         ImGuiTableFlags_Resizable)) {
            for (const PropertyRow& row :
                 session_.world()->properties(*selection_.primary())) {
                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0);
                ImGui::TextUnformatted(row.first.c_str());
                ImGui::TableSetColumnIndex(1);
                std::string value = row.second;
                property_value(row.first, value);
            }
            ImGui::EndTable();
        }
    }
    reveal_trigger_ = false;
    ImGui::End();
}

bool DetailsPanel::content() {
    const std::optional<DetailsSubject> subject = model_.subject();
    if (!subject) {
        return false;
    }

    header(*subject);

    TableGrid* robots = model_.robots();
    for (const DetailSection& section : model_.sections(*subject)) {
        const bool trigger = section.title == EntityDetails::trigger;
        if (trigger && reveal_trigger_) {
            ImGui::SetNextItemOpen(true);
            ImGui::SetScrollHereY(0.0f);
        }
        if (!ImGui::CollapsingHeader(section.title.c_str(),
                                     ImGuiTreeNodeFlags_DefaultOpen)) {
            continue;
        }

        rows(subject->layer, subject->keys, section);
        if (section.title == kind_name(EntityKind::Robot)) {
            robots_.draw(subject->layer, subject->entities, robots);
        }

        if (!trigger) {
            continue;
        }

        // One record's link tools, chain and exit (several: the rows only).
        if (subject->keys.size() == std::size_t{1}) {
            triggers_.draw();
            ImGui::Separator();
        }
        if (ImGui::Button("Open in Trigger graph")) {
            graph_.show_selected();
        }
        help_tips::item(HelpPanel::Details, "Open in Trigger graph");
    }

    models_.draw(*subject->map, subject->entities, robots);
    return true;
}

void DetailsPanel::header(const DetailsSubject& subject) {
    const DetailsHeader header = DetailsModel::header(subject);
    ImGui::TextUnformatted(header.title.c_str());
    help_tips::item(HelpPanel::Details, "header");
    ImGui::TextDisabled("%s", header.note.c_str());
}

void DetailsPanel::rows(const std::string& layer, const std::vector<int>& keys,
                        const DetailSection& section) {
    const bool linked_exit = section.title == EntityDetails::trigger &&
                             keys.size() == std::size_t{1} &&
                             triggers_.linked_exit();
    const auto shown = [&](const DetailRow& row) {
        return row.view != DetailView::Hidden &&
               !(linked_exit &&
                 std::find(exit_rows.begin(), exit_rows.end(), row.label) !=
                     exit_rows.end());
    };

    // The label column as wide as its longest label: a narrow panel cuts
    // the values, not the labels.
    float label_width = 0.0f;
    for (const DetailRow& row : section.rows) {
        if (!shown(row)) {
            continue;
        }
        const ItemHelp* help =
            help_tips::find(HelpPanel::Details, section.title, row.label);
        label_width = std::max(
            label_width,
            ImGui::CalcTextSize(help != nullptr ? help->label
                                                : row.label.c_str())
                .x);
    }

    const std::string table = "##" + section.title;
    if (!ImGui::BeginTable(
            table.c_str(), 2,
            ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_Resizable)) {
        return;
    }
    ImGui::TableSetupColumn("label", ImGuiTableColumnFlags_WidthFixed,
                            label_width + ImGui::GetStyle().CellPadding.x);
    ImGui::TableSetupColumn("value", ImGuiTableColumnFlags_WidthStretch);

    for (const DetailRow& row : section.rows) {
        if (!shown(row)) {
            continue;
        }

        // The row's plain label and tooltip; MCP keeps the row's own label.
        const ItemHelp* help =
            help_tips::find(HelpPanel::Details, section.title, row.label);
        ImGui::TableNextRow();
        ImGui::TableSetColumnIndex(0);
        ImGui::TextUnformatted(help != nullptr ? help->label
                                               : row.label.c_str());
        help_tips::item(HelpPanel::Details, help);
        ImGui::TableSetColumnIndex(1);
        ImGui::SetNextItemWidth(-1.0f);
        ImGui::PushID(row.key().c_str());
        widget(layer, keys, row);
        help_tips::item(HelpPanel::Details, help);
        ImGui::PopID();
    }

    ImGui::EndTable();
}

void DetailsPanel::widget(const std::string& layer,
                          const std::vector<int>& keys, const DetailRow& row) {
    switch (row.kind) {
        case DetailKind::Text:
            ImGui::TextUnformatted(row.shown.empty() ? row.text.c_str()
                                                     : row.shown.c_str());
            return;
        case DetailKind::Bool: {
            bool on = row.value.value_or(0) == 1;
            ImGui::PushItemFlag(ImGuiItemFlags_MixedValue, row.mixed());
            if (ImGui::Checkbox("##b", &on)) {
                model_.set(layer, keys, row, row.mixed() || on ? 1 : 0,
                           DetailCommit::Step);
            }
            ImGui::PopItemFlag();
            return;
        }
        case DetailKind::Choice:
            choice(layer, keys, row);
            return;
        default:
            // A number with names ("death act") is picked by its name.
            if (!row.names.empty()) {
                choice(layer, keys, row);
                return;
            }
            number(layer, keys, row);
            return;
    }
}

void DetailsPanel::choice(const std::string& layer,
                          const std::vector<int>& keys, const DetailRow& row) {
    // The panel's names when the row has them (acts without a leading hex).
    const std::vector<DetailChoice>& choices =
        row.names.empty() ? row.choices : row.names;
    std::string preview = EntityDetails::mixed;
    if (!row.mixed()) {
        preview = std::to_string(row.value.value_or(0));
        for (const DetailChoice& c : choices) {
            if (c.value == row.value.value_or(0)) {
                preview = c.label;
                break;
            }
        }
    }

    if (const std::optional<int> picked =
            widgets_.combo(preview, choices, row.value)) {
        model_.set(layer, keys, row, *picked, DetailCommit::Step);
    }
}

void DetailsPanel::number(const std::string& layer,
                          const std::vector<int>& keys, const DetailRow& row) {
    const bool editing = widgets_.edit && widgets_.edit->first == row.key();
    int value = editing ? widgets_.edit->second : row.value.value_or(0);
    const PanelUnit unit = DetailsModel::unit(row);
    const char* const mixed =
        row.mixed() && !editing ? EntityDetails::mixed : nullptr;

    // Degrees and world height are shown, DOS units stored: an untouched
    // value stays exact, and a drag that rounds back to it is no edit. An
    // angle wraps round instead of stopping (no clamp).
    bool changed = false;
    if (unit == PanelUnit::Plain) {
        changed = ImGui::DragInt(
            "##n", &value,
            DetailsModel::is_position(row) ? position_speed : value_speed,
            row.min, row.max, mixed != nullptr ? mixed : "%d");
    } else {
        const bool angle = unit == PanelUnit::Degrees;
        float shown = static_cast<float>(panel_units::shown(unit, value));
        const bool moved = ImGui::DragFloat(
            "##n", &shown, angle ? angle_speed : position_speed, 0.0f, 0.0f,
            mixed != nullptr ? mixed : (angle ? "%.1f deg" : "%.0f"),
            ImGuiSliderFlags_NoRoundToFormat);
        const std::optional<int> stored =
            moved ? panel_units::edited(unit, value, shown) : std::nullopt;
        changed = stored.has_value();
        value = stored.value_or(value);
    }
    if (ImGui::IsItemActivated()) {
        model_.end_drag();
    }

    if (changed) {
        value = DetailsModel::stored(row, value);
        changed = !row.value || value != *row.value || editing;
    }

    if (changed) {
        widgets_.edit = std::make_pair(row.key(), value);
        if (keys.size() == std::size_t{1}) {
            model_.set(layer, keys, row, value, DetailCommit::Drag);
        }
    }

    if (!ImGui::IsItemDeactivated()) {
        return;
    }

    if (ImGui::IsItemDeactivatedAfterEdit() && keys.size() > std::size_t{1} &&
        widgets_.edit && widgets_.edit->first == row.key()) {
        model_.set(layer, keys, row, widgets_.edit->second, DetailCommit::Step);
    }

    widgets_.edit.reset();
    model_.end_drag();
}

bool DetailsPanel::property_value(const std::string& property,
                                  std::string& value) {
    const std::optional<std::array<int, 3>> fields = model_.fields(property);
    if (!fields) {
        ImGui::TextUnformatted(value.c_str());
        return false;
    }

    const bool angles = property != DetailsModel::position_property;
    std::array<int, 3> values = *fields;
    ImGui::SetNextItemWidth(-1.0f);
    const std::string label = "##" + property;
    const bool edited =
        ImGui::DragInt3(label.c_str(), values.data(), angles ? 1.0f : 4.0f);

    if (ImGui::IsItemActivated()) {
        model_.end_drag();
    }

    if (edited) {
        model_.set_fields(property, values);
    }

    if (ImGui::IsItemDeactivated()) {
        model_.end_drag();
    }
    return edited;
}

}  // namespace skynet::editor
