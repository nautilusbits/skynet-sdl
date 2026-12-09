#include "editor/mission_browser.h"

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <exception>
#include <memory>
#include <optional>
#include <vector>

#include <imgui.h>

#include "retroeng/core/log.h"
#include "assets/missions/mission_table.h"
#include "assets/missions/mod_missions.h"
#include "editor/editor_session.h"
#include "editor/unsaved_prompt.h"
#include "formats/briefing.h"
#include "formats/bsa.h"
#include "formats/net_level_list.h"

namespace skynet::editor {

namespace {

std::string trim(std::string text) {
    const std::size_t first = text.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) {
        return "";
    }
    const std::size_t last = text.find_last_not_of(" \t\r\n");
    return text.substr(first, last - first + 1);
}

}  // namespace

MissionBrowser::MissionBrowser(EditorSession& session, UnsavedPrompt& prompt)
    : session_(session), prompt_(prompt) {}

void MissionBrowser::draw_missions() {
    if (!show_open_) {
        return;
    }

    ImGui::SetNextWindowSize(ImVec2(460.0f, 380.0f), ImGuiCond_FirstUseEver);
    if (ImGui::Begin("Open Mission", &show_open_)) {
        ImGui::TextUnformatted("Double-click a mission to open it");
        for (formats::GameKind kind :
             {formats::GameKind::SkyNet, formats::GameKind::FutureShock}) {
            if (session_.data_of(kind) == nullptr) {
                continue;
            }

            ImGui::SeparatorText(kind == formats::GameKind::FutureShock
                                     ? "FUTURE SHOCK"
                                     : "SKYNET");
            ImGui::PushID(static_cast<int>(kind));
            // Playable() is a fresh table (the mods add missions), so it is
            // kept while its missions are read.
            const missions::MissionTable missions =
                missions::MissionTable::playable(kind);
            for (const missions::Mission& mission : missions.missions()) {
                const OpenTarget target{kind, mission.number, false};
                if (ImGui::Selectable(
                        mission_label(kind, mission.number).c_str(),
                        session_.current() == target,
                        ImGuiSelectableFlags_AllowDoubleClick) &&
                    ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
                    show_open_ = false;
                    prompt_.request_open(target);
                }
            }
            ImGui::PopID();
        }
    }
    ImGui::End();
}

void MissionBrowser::draw_arenas() {
    if (!show_arenas_) {
        return;
    }

    ImGui::SetNextWindowSize(ImVec2(460.0f, 320.0f), ImGuiCond_FirstUseEver);
    if (ImGui::Begin("Open Arena", &show_arenas_)) {
        ImGui::TextUnformatted("Deathmatch arenas: double-click to open");
        ImGui::Separator();

        formats::GameData* data = session_.data_of(formats::GameKind::SkyNet);
        std::vector<formats::NetLevel> levels;
        if (data != nullptr) {
            const std::optional<std::vector<std::uint8_t>> bytes =
                data->read_loose(formats::NetLevelList::file_name);
            if (bytes) {
                levels = formats::NetLevelList::parse(*bytes);
            }
            // Load(): a list that reads to nothing is the built-in one too.
            if (levels.empty()) {
                levels = formats::NetLevelList::built_in();
            }
        }

        int index = 0;
        for (const formats::NetLevel& level : levels) {
            const OpenTarget target{formats::GameKind::SkyNet, level.map, true};
            const std::string label = level.map_name() + "  " + level.name +
                                      "##" + std::to_string(index++);
            if (ImGui::Selectable(label.c_str(), session_.current() == target,
                                  ImGuiSelectableFlags_AllowDoubleClick) &&
                ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
                show_arenas_ = false;
                prompt_.request_open(target);
            }
        }
    }
    ImGui::End();
}

std::string MissionBrowser::mission_label(formats::GameKind game, int number) {
    auto found = mission_names_.find(game);
    if (found == mission_names_.end()) {
        formats::GameData* data = session_.data_of(game);
        found = mission_names_
                    .emplace(game, data != nullptr
                                       ? MissionBrowser::mission_names(*data)
                                       : std::map<int, std::string>{})
                    .first;
    }

    const auto label = found->second.find(number);
    if (label != found->second.end()) {
        return label->second;
    }

    char text[16];
    std::snprintf(text, sizeof(text), "%2d", number);
    return text;
}

std::map<int, std::string> MissionBrowser::mission_names(
    formats::GameData& data) {
    std::map<int, std::string> names;

    std::unique_ptr<formats::BsaArchive> brif;
    try {
        if (data.exists("MDMDBRIF.BSA")) {
            brif = data.open_archive("MDMDBRIF.BSA");
        }
    } catch (const std::exception& e) {
        retroeng::Log::warn(
            "Edit", std::string("MDMDBRIF.BSA does not open (") + e.what() +
                        "): the missions go by number");
    }

    // Playable() is a fresh table (the mods add missions), so it is kept while
    // its missions are read.
    const missions::MissionTable missions =
        missions::MissionTable::playable(data.game());
    for (const missions::Mission& mission : missions.missions()) {
        char file[32];
        std::snprintf(file, sizeof(file), "%03d.TXT", mission.start_map);

        std::optional<std::vector<std::uint8_t>> bytes;
        if (brif != nullptr) {
            bytes = brif->read(file);
        }
        if (!bytes) {
            bytes = missions::ModMissions::briefing(file);
        }

        std::string title;
        if (bytes) {
            const formats::Briefing briefing = formats::Briefing::parse(*bytes);
            for (const std::string& entry : briefing.missions()) {
                if (!trim(entry).empty()) {
                    title = trim(entry);
                    break;
                }
            }
        }
        if (title.size() > 56) {
            title = title.substr(0, 55) + "...";
        }

        char line[256];
        std::snprintf(line, sizeof(line), "%2d  MAP.%03d  %s", mission.number,
                      mission.start_map, title.c_str());
        names[mission.number] = line;
    }

    return names;
}

}  // namespace skynet::editor
