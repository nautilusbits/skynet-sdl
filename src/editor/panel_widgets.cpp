#include "editor/panel_widgets.h"

#include <charconv>
#include <cstdio>
#include <string>
#include <system_error>

#include <imgui.h>

#include "editor/editor_prefs.h"
#include "editor/help_tips.h"
#include "editor/prefs_file.h"

namespace skynet::editor {

bool int_field(const char* label, int& value) {
    char text[32];
    std::snprintf(text, sizeof(text), "%d", value);
    if (!ImGui::InputText(label, text, sizeof(text),
                          ImGuiInputTextFlags_EnterReturnsTrue |
                              ImGuiInputTextFlags_CharsDecimal)) {
        return false;
    }
    int typed = 0;
    const char* end = text + std::char_traits<char>::length(text);
    const std::from_chars_result parsed = std::from_chars(text, end, typed);
    if (parsed.ec != std::errc() || parsed.ptr != end) {
        return false;
    }
    value = typed;
    return true;
}

void view_distance_slider(PrefsFile& prefs_file) {
    EditorPrefs& prefs = prefs_file.prefs();
    float far = prefs.draw_distance;
    const char* label = far <= 0.0f ? "map's own" : "%.0f";
    const bool moved = ImGui::SliderFloat("View distance", &far, 0.0f,
                                          EditorPrefs::max_draw_distance, label,
                                          ImGuiSliderFlags_Logarithmic);
    help_tips::item(HelpPanel::Menus, "View distance");
    if (!moved) {
        return;
    }

    // Below the range's start: back to the map's own.
    prefs.draw_distance = far < EditorPrefs::min_draw_distance
                              ? 0.0f
                              : EditorPrefs::view_distance(far);
    prefs_file.mark();
}

}  // namespace skynet::editor
