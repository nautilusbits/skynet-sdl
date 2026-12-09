#include "editor/log_panel.h"

#include <imgui.h>

#include "retroeng/core/log.h"
#include "retroeng/core/math.h"
#include "editor/editor_layout.h"
#include "editor/editor_panels.h"

namespace skynet::editor {

LogPanel::LogPanel(retroeng::LogRing& ring, EditorLayout& layout)
    : ring_(ring), layout_(layout) {}

void LogPanel::draw(const retroeng::Vec2& at, const retroeng::Vec2& size) {
    layout_.panel_at(at, size);
    if (layout_.begin_panel(EditorPanel::Log)) {
        log_lines_.clear();
        ring_.copy_last(500, log_lines_);
        const bool bottom =
            ImGui::GetScrollY() >= ImGui::GetScrollMaxY() - 1.0f;
        for (const std::string& line : log_lines_) {
            ImGui::TextUnformatted(line.c_str());
        }

        if (bottom) {
            ImGui::SetScrollHereY(1.0f);
        }
    }
    ImGui::End();
}

}  // namespace skynet::editor
