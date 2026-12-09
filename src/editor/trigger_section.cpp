#include "editor/trigger_section.h"

#include <algorithm>
#include <cstddef>
#include <optional>
#include <vector>

#include <imgui.h>

#include "retroeng/core/world_definition.h"
#include "editor/help_tips.h"
#include "editor/panel_widgets.h"
#include "editor/trigger_graph.h"
#include "formats/map_file.h"

namespace skynet::editor {

TriggerSection::TriggerSection(EditorSession& session, ShownLevel& shown,
                               Selection& selection, ViewClick& click,
                               TransformTool& transform)
    : fields_(session, shown, selection, click, transform) {}

void TriggerSection::draw() {
    const std::optional<TriggerSubject> subject = fields_.subject();
    if (!subject) {
        return;
    }

    link_tools(*subject);
    ImGui::Separator();
    chain_list(*subject);
    exit_fields(*subject);
}

bool TriggerSection::linked_exit() const {
    const std::optional<TriggerSubject> subject = fields_.subject();
    return subject && fields_.exit(*subject).link != nullptr;
}

void TriggerSection::set_next(const std::string& layer, int key, int next) {
    fields_.set_next(layer, key, next);
}

void TriggerSection::link_tools(const TriggerSubject& s) {
    if (s.map == nullptr) {
        return;
    }
    const formats::MapEntity& e = *s.entity;

    // A mesh without a link record: it needs one before it can trigger.
    if (fields_.no_link(s)) {
        ImGui::TextDisabled("Not a trigger.");
        ImGui::SameLine();
        if (ImGui::Button(help_texts::label(HelpPanel::Triggers,
                                            "Add link record"))) {
            fields_.add_link(s);
        }
        help_tips::item(HelpPanel::Triggers, "Add link record");
        return;
    }

    if (fields_.marker(s)) {
        ImGui::PushStyleColor(ImGuiCol_Text,
                              ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
        ImGui::TextWrapped(
            "For a robot spawn, Then triggers is the path it follows.");
        ImGui::PopStyleColor();
        help_tips::item(HelpPanel::Triggers, "marker");
    }

    if (ImGui::Button(fields_.picking(s) ? "Click an object... (Esc)###pick"
                                         : "Pick in view###pick")) {
        fields_.toggle_pick(s);
    }
    help_tips::item(HelpPanel::Triggers, "pick");

    ImGui::SameLine();
    ImGui::BeginDisabled(e.link_next == 0);
    if (ImGui::Button(help_texts::label(HelpPanel::Triggers, "Clear"))) {
        fields_.set_next(s.layer, e.file_offset, 0);
    }
    ImGui::EndDisabled();
    help_tips::item(HelpPanel::Triggers, "Clear");
    if (fields_.next_lost(s)) {
        ImGui::TextColored(ImVec4(1.0f, 0.8f, 0.3f, 1.0f),
                           "Then triggers points to nothing on this map");
    }
}

void TriggerSection::chain_list(const TriggerSubject& s) {
    if (s.map == nullptr) {
        return;
    }

    const TriggerChain chain = fields_.chain(s);
    if (chain.records.size() <= 1) {
        ImGui::TextUnformatted("Chain: not linked");
    } else {
        ImGui::Text("Chain: %d records", static_cast<int>(chain.records.size()));
    }
    if (chain.incoming > 1) {
        ImGui::SameLine();
        ImGui::TextDisabled("(%d lead in; the first is shown)", chain.incoming);
    }
    if (chain.records.size() <= 1) {
        return;
    }

    const float height = ImGui::GetTextLineHeightWithSpacing() *
                         static_cast<float>(std::min<int>(
                             static_cast<int>(chain.records.size()) + 1, 9));
    if (ImGui::BeginChild("chain", ImVec2(0.0f, height),
                          ImGuiChildFlags_Borders)) {
        for (std::size_t i = 0; i < chain.records.size(); ++i) {
            const int key = chain.records[i];
            const std::string text =
                fields_.chain_label(s, static_cast<int>(i), key);
            if (text.empty()) {
                continue;
            }
            const std::string label = text + "###chain" + std::to_string(key);
            if (ImGui::Selectable(label.c_str(), static_cast<int>(i) == chain.at) &&
                static_cast<int>(i) != chain.at) {
                fields_.select_record(key);
            }
        }
        if (chain.loop) {
            ImGui::TextDisabled("-> (back into the chain: a loop)");
        }
    }
    ImGui::EndChild();
}

void TriggerSection::exit_fields(const TriggerSubject& s) {
    // Only an exit shows its part.
    const TriggerExit x = fields_.exit(s);
    if (x.link == nullptr && !x.exit_act) {
        return;
    }

    ImGui::Separator();

    if (x.link == nullptr) {
        ImGui::TextUnformatted(TriggerFields::unlinked_text(s).c_str());
    } else {
        ImGui::TextUnformatted("Exit");
    }

    ImGui::BeginDisabled(!x.editable);
    if (x.link == nullptr) {
        if (ImGui::Button(
                help_texts::label(HelpPanel::Triggers, "Add exit link"))) {
            fields_.add_exit(s);
        }
        help_tips::item(HelpPanel::Triggers, "Add exit link");
    } else {
        const retroeng::WorldLink link = *x.link;
        const std::string target = TriggerFields::exit_target(link);
        ImGui::SetNextItemWidth(ImGui::GetFontSize() * 10.0f);
        const bool listed = ImGui::BeginCombo(
            help_texts::label(HelpPanel::Triggers, "to"), target.c_str());
        help_tips::item(HelpPanel::Triggers, "to");
        if (listed) {
            for (const std::string& choice : fields_.exit_choices()) {
                if (ImGui::Selectable(choice.c_str(), choice == target)) {
                    fields_.set_exit_target(link, choice);
                }
            }
            ImGui::EndCombo();
        }

        int arrival = link.arrival;
        ImGui::SetNextItemWidth(ImGui::GetFontSize() * 7.0f);
        if (int_field(help_texts::label(HelpPanel::Triggers, "arrival set"),
                      arrival)) {
            fields_.set_exit_arrival(link, arrival);
        }
        help_tips::item(HelpPanel::Triggers, "arrival set");

        if (ImGui::Button(
                help_texts::label(HelpPanel::Triggers, "Remove exit link"))) {
            fields_.remove_exit(link);
        }
        help_tips::item(HelpPanel::Triggers, "Remove exit link");
    }
    ImGui::EndDisabled();
}

}  // namespace skynet::editor
