#include "editor/status_bar.h"

#include <cmath>
#include <cstdio>

#include <imgui.h>

#include "retroeng/core/log.h"
#include "retroeng/core/world_definition.h"
#include "assets/missions/mission_file.h"
#include "core/look.h"
#include "editor/editor_camera.h"
#include "editor/editor_session.h"
#include "editor/editor_versions.h"
#include "editor/editor_world.h"
#include "editor/selection.h"
#include "editor/shown_level.h"
#include "editor/view_choices.h"
#include "formats/game_data.h"
#include "formats/map_file.h"

namespace skynet::editor {

StatusBar::StatusBar(EditorSession& session, ShownLevel& shown,
                     Selection& selection, EditorCamera& camera,
                     const ViewChoices& view, retroeng::LogRing& ring)
    : session_(session),
      shown_(shown),
      selection_(selection),
      camera_(camera),
      view_(view),
      ring_(ring) {}

float StatusBar::draw(float fps, const std::string& mcp) {
    const ImVec2 size = ImGui::GetIO().DisplaySize;
    const float height = ImGui::GetFrameHeight();
    const ImGuiViewport* main = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(ImVec2(main->Pos.x, main->Pos.y + size.y - height));
    ImGui::SetNextWindowSize(ImVec2(size.x, height));
    ImGui::SetNextWindowViewport(main->ID);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(8.0f, 3.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
    constexpr ImGuiWindowFlags flags =
        ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
        ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing |
        ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoBringToFrontOnFocus |
        ImGuiWindowFlags_NoDocking;
    if (ImGui::Begin("##status", nullptr, flags)) {
        // The status clipped short of the versions in the right corner.
        const float line =
            ImGui::CalcTextSize(EditorVersions::line().c_str()).x;
        const float right =
            ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x;
        const ImVec2 start = ImGui::GetCursorScreenPos();
        ImGui::PushClipRect(
            start,
            ImVec2(ImGui::GetWindowPos().x + right - line - 16.0f,
                   start.y + height),
            true);
        ImGui::TextUnformatted(text(fps, mcp).c_str());
        ImGui::PopClipRect();
        ImGui::SameLine(right - line);
        ImGui::TextDisabled("%s", EditorVersions::line().c_str());
    }
    ImGui::End();
    ImGui::PopStyleVar(2);
    return height;
}

std::string StatusBar::text(float fps, const std::string& mcp) {
    std::string mission = "-";
    if (session_.arena_open()) {
        mission = "arena " + missions::MissionFile::map_name(
                                 session_.current_open().number);
    } else if (session_.world() != nullptr) {
        const missions::MissionFile& file = session_.world()->mission();
        mission = (file.game() == formats::GameKind::FutureShock ? "FS " : "") +
                  std::to_string(file.number());
    }

    std::string map = "-";
    if (shown_.instance() && session_.world() != nullptr) {
        const retroeng::WorldInstance* instance =
            session_.world()->world().instance(*shown_.instance());
        if (instance != nullptr) {
            char text[160];
            std::snprintf(text, sizeof(text), "%s MAP.%03d",
                          instance->id.c_str(), EditorWorld::map_of(*instance));
            map = text;
        }
    }

    std::string selection = "-";
    if (selection_.primary()) {
        if (selection_.primary()->is_instance()) {
            selection = "instance " + selection_.primary()->instance;
        } else {
            const formats::MapEntity* entity = session_.entity_at(
                selection_.primary()->instance, selection_.primary()->entity);
            if (entity != nullptr) {
                selection = kind_name(EditorWorld::kind_of(*entity)) + " @" +
                            std::to_string(selection_.primary()->entity);
            } else {
                selection = "@" + std::to_string(selection_.primary()->entity);
            }
        }
    }

    last_line_.clear();
    ring_.copy_last(1, last_line_);
    const std::string last = last_line_.empty() ? "" : last_line_.front();

    float yaw =
        std::fmodf(camera_.yaw * 180.0f / 3.14159265358979323846f, 360.0f);
    if (yaw < 0.0f) {
        yaw += 360.0f;
    }

    char line[2048];
    std::snprintf(
        line, sizeof(line),
        "Mission %s | %s | %s | cam %.0f, %.0f, %.0f yaw %.0f | sel %s | %s | "
        "%.0f fps%s | %s",
        mission.c_str(), map.c_str(),
        view_.look_name(),
        camera_.eye.x, camera_.eye.y, camera_.eye.z, yaw, selection.c_str(),
        session_.is_dirty() ? "modified" : "unmodified", fps, mcp.c_str(),
        last.c_str());
    return line;
}

}  // namespace skynet::editor
