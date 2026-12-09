#include "editor/mission_panel.h"

#include <algorithm>
#include <cstdio>
#include <iterator>
#include <string>
#include <vector>

#include <imgui.h>

#include "retroeng/core/math.h"
#include "editor/editor_layout.h"
#include "editor/editor_panels.h"
#include "editor/help_tips.h"
#include "editor/panel_widgets.h"

namespace skynet::editor {

MissionPanel::MissionPanel(EditorSession& session, ShownLevel& shown,
                           Selection& selection, MissionOpener& opener,
                           EditorLayout& layout)
    : form_(session, shown, selection, opener), layout_(layout) {}

void MissionPanel::draw(const retroeng::Vec2& at, const retroeng::Vec2& size) {
    layout_.panel_at(at, size);
    if (!layout_.begin_panel(EditorPanel::Mission)) {
        ImGui::End();
        return;
    }
    help_tips::window(HelpPanel::Mission);

    const std::string missing = form_.missing();
    if (!missing.empty()) {
        ImGui::TextDisabled("%s", missing.c_str());
    } else {
        fields();
    }
    ImGui::End();
}

void MissionPanel::fields() {
    ImGui::TextUnformatted(form_.heading().c_str());

    int mode = form_.mode();
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 7.0f);
    if (ImGui::Combo(help_texts::label(HelpPanel::Mission,
                                       "vehicle (mission table)"),
                     &mode, "On foot\0Jeep\0HK\0")) {
        form_.set_mode(mode);
    }
    help_tips::item(HelpPanel::Mission, "vehicle (mission table)");

    const std::string start = form_.start_instance();
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 8.0f);
    const bool starts = ImGui::BeginCombo(
        help_texts::label(HelpPanel::Mission, "start"), start.c_str());
    help_tips::item(HelpPanel::Mission, "start");
    if (starts) {
        for (const std::string& id : form_.instance_ids()) {
            if (ImGui::Selectable(id.c_str(), id == start)) {
                form_.set_start(id);
            }
        }
        ImGui::EndCombo();
    }
    ImGui::SameLine();
    int arrival = form_.start_arrival();
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 5.0f);
    if (int_field(help_texts::label(HelpPanel::Mission, "arrival"),
                  arrival)) {
        form_.set_arrival(arrival);
    }
    help_tips::item(HelpPanel::Mission, "arrival");

    const ImGuiTableFlags flags =
        ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV |
        ImGuiTableFlags_Resizable | ImGuiTableFlags_ScrollY;
    const float table_height =
        std::max(80.0f, ImGui::GetContentRegionAvail().y -
                            ImGui::GetFrameHeightWithSpacing() * 1.2f);
    if (ImGui::BeginTable("instances", 6, flags, ImVec2(0.0f, table_height))) {
        ImGui::TableSetupScrollFreeze(0, 1);
        constexpr const char* headers[] = {"instance", "map",     "group",
                                           "music",    "vehicle", ""};
        for (const char* header : headers) {
            ImGui::TableSetupColumn(help_texts::label(HelpPanel::Mission, header));
        }

        // The header row by hand: each header its tooltip.
        ImGui::TableNextRow(ImGuiTableRowFlags_Headers);
        for (int column = 0; column < static_cast<int>(std::size(headers));
             ++column) {
            ImGui::TableSetColumnIndex(column);
            ImGui::TableHeader(
                help_texts::label(HelpPanel::Mission, headers[column]));
            help_tips::item(HelpPanel::Mission, headers[column]);
        }
        for (const InstanceRow& row : form_.rows()) {
            ImGui::PushID(row.id.c_str());
            ImGui::TableNextRow();

            ImGui::TableSetColumnIndex(0);
            if (ImGui::Selectable(row.id.c_str(), row.shown,
                                  ImGuiSelectableFlags_SpanAllColumns |
                                      ImGuiSelectableFlags_AllowOverlap)) {
                form_.show(row.id);
            }

            ImGui::TableSetColumnIndex(1);
            ImGui::TextUnformatted(row.layer.c_str());

            ImGui::TableSetColumnIndex(2);
            char group[64];
            std::snprintf(group, sizeof(group), "%s", row.group.c_str());
            ImGui::SetNextItemWidth(-1.0f);
            if (ImGui::InputText("##group", group, sizeof(group),
                                 ImGuiInputTextFlags_EnterReturnsTrue)) {
                form_.set_group(row.id, group);
            }
            help_tips::item(HelpPanel::Mission, "group");

            ImGui::TableSetColumnIndex(3);
            char music[64];
            std::snprintf(music, sizeof(music), "%s", row.music.c_str());
            ImGui::SetNextItemWidth(-1.0f);
            if (ImGui::InputText("##music", music, sizeof(music),
                                 ImGuiInputTextFlags_EnterReturnsTrue)) {
                form_.set_music(row.id, music);
            }
            help_tips::item(HelpPanel::Mission, "music");

            ImGui::TableSetColumnIndex(4);
            int vehicle = row.vehicle;
            ImGui::SetNextItemWidth(-1.0f);
            if (ImGui::Combo("##vehicle", &vehicle,
                             "As mission\0On foot\0Jeep\0HK\0")) {
                form_.set_vehicle(row.id, vehicle);
            }
            help_tips::item(HelpPanel::Mission, "vehicle");

            ImGui::TableSetColumnIndex(5);
            ImGui::BeginDisabled(row.start);
            if (ImGui::SmallButton("x")) {
                form_.remove(row.id);
            }
            ImGui::EndDisabled();
            help_tips::item(HelpPanel::Mission, "x");
            ImGui::PopID();
        }
        ImGui::EndTable();
    }

    char new_id[64];
    std::snprintf(new_id, sizeof(new_id), "%s", new_instance_id_.c_str());
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 6.0f);
    if (ImGui::InputTextWithHint("##newId", "new id", new_id, sizeof(new_id))) {
        new_instance_id_ = new_id;
    }
    help_tips::item(HelpPanel::Mission, "new id");
    ImGui::SameLine();
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 5.0f);
    ImGui::InputInt("MAP number##newMap", &new_instance_map_, 0, 0);
    help_tips::item(HelpPanel::Mission, "MAP number");
    ImGui::SameLine();
    ImGui::BeginDisabled(!form_.can_add(new_instance_id_, new_instance_map_));
    if (ImGui::Button(help_texts::label(HelpPanel::Mission, "Add instance"))) {
        form_.add(new_instance_id_, new_instance_map_);
        new_instance_id_.clear();
    }
    ImGui::EndDisabled();
    help_tips::item(HelpPanel::Mission, "Add instance");
}

}  // namespace skynet::editor
