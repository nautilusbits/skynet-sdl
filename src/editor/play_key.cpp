#include "editor/play_key.h"

#include <imgui.h>

namespace skynet::editor {
namespace {

// The Assets panel's focus last frame (C# PlayKey.AssetsFocused).
bool assets_focused_state = false;

}  // namespace

bool PlayKey::assets_focused() { return assets_focused_state; }

void PlayKey::set_assets_focused(bool value) {
    assets_focused_state = value;
}

bool PlayKey::handle(Playback& viewer, const PlayKeyInput& key) {
    if (!key.space || !key.focused || key.typing) {
        return false;
    }

    viewer.toggle_play();
    return true;
}

PlayKeyInput PlayKey::read(PlayFocus focus) {
    PlayKeyInput key;
    key.space = ImGui::IsKeyPressed(ImGuiKey_Space, false);
    key.focused =
        ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) ||
        (focus == PlayFocus::AssetViewer && assets_focused_state);
    key.typing = ImGui::GetIO().WantTextInput;
    return key;
}

void PlayKey::poll(Playback& viewer, PlayFocus focus) {
    handle(viewer, read(focus));
}

void PlayKey::tooltip() {
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("%s", tip);
    }
}

}  // namespace skynet::editor
