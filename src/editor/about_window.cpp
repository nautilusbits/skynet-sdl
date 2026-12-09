#include "editor/about_window.h"

#include <algorithm>
#include <string>

#include <imgui.h>

#include "retroeng/core/command_args.h"
#include "retroeng/core/command_registry.h"
#include "retroeng/core/log.h"
#include "retroeng/editor/imgui_host.h"
#include "editor/editor_prefs.h"
#include "editor/editor_session.h"
#include "editor/editor_window.h"
#include "editor/title_art.h"
#include "ui/menu/menu_layout.h"
#include "ui/menu/screens.h"

namespace skynet::editor {

namespace {

// The About banner's darkening.
constexpr float banner_shade = 0.72f;

// The name's size in font heights.
constexpr float title_size = 3.4f;

// The About window's width; its height fits the text (0: ImGui's auto-fit).
constexpr float about_width = 520.0f;
constexpr float banner_height = 150.0f;

ImU32 colour(float r, float g, float b, float a) {
    return ImGui::ColorConvertFloat4ToU32(ImVec4(r, g, b, a));
}

ImVec2 text_size(const std::string& text, float size) {
    const ImVec2 base = ImGui::CalcTextSize(text.c_str());
    const float scale = size / std::max(ImGui::GetFontSize(), 1.0f);
    return ImVec2(base.x * scale, base.y * scale);
}

/// Text centred on x at y in a font size: its height.
float centred(ImDrawList* list, const std::string& text, float size, float x,
              float y, ImU32 text_colour) {
    const ImVec2 extent = text_size(text, size);
    list->AddText(ImGui::GetFont(), size, ImVec2(x - extent.x * 0.5f, y),
                  text_colour, text.c_str());
    return extent.y;
}

}  // namespace

AboutWindow::AboutWindow(EditorSession& session, EditorWindow& window,
                         const EditorPrefs& prefs)
    : session_(session), window_(window), prefs_(prefs) {}

void AboutWindow::draw() {
    if (!about_.is_open()) {
        return;
    }

    const ImGuiViewport* main = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(ImVec2(main->Pos.x + main->Size.x * 0.5f,
                                   main->Pos.y + main->Size.y * 0.5f),
                            ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(about_width * prefs_.ui_scale, 0.0f),
                             ImGuiCond_Always);
    bool open = true;
    constexpr ImGuiWindowFlags flags =
        ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse |
        ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoSavedSettings |
        ImGuiWindowFlags_NoScrollbar;
    if (ImGui::Begin("About SkyNetEdit", &open, flags)) {
        body();
        if (ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) &&
            ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
            open = false;
        }
    }

    ImGui::End();
    about_.keep(open && about_.is_open());
}

void AboutWindow::register_commands(
    retroeng::commands::CommandRegistry& commands) {
    using retroeng::commands::CommandArgs;
    commands.add(
        "help.about", "help.about",
        [this](const CommandArgs&) {
            about_.show();
            return std::string("About: open");
        },
        "Help > About");
    commands.add(
        "help.version", "help.version",
        [this](const CommandArgs&) {
            return AboutBox::version_info(
                window_.renderer()->gpu().device,
                retroeng::render::gpu_backends::name(
                    window_.renderer()->gpu().backend));
        },
        "the version info Help > About copies");
}

void AboutWindow::body() {
    // The banner: the art darkened, the name on it.
    const float width = ImGui::GetContentRegionAvail().x;
    const ImVec2 min = ImGui::GetCursorScreenPos();
    const ImVec2 max(min.x + width, min.y + banner_height * prefs_.ui_scale);
    ImDrawList* list = ImGui::GetWindowDrawList();
    title_banner(list, min, max, banner_shade);
    const float line = ImGui::GetFontSize();
    float y = (min.y + max.y) * 0.5f - line * title_size * 0.6f;
    y += centred(list, AboutBox::title, line * title_size * 0.8f,
                 (min.x + max.x) * 0.5f, y, colour(1.0f, 1.0f, 1.0f, 1.0f));
    centred(list, menu::MainMenuScreen::version_label(), line,
            (min.x + max.x) * 0.5f, y, colour(0.83f, 0.93f, 0.84f, 0.85f));
    ImGui::Dummy(ImVec2(max.x - min.x, max.y - min.y));

    const std::string info =
        AboutBox::version_info(window_.renderer()->gpu().device,
                               retroeng::render::gpu_backends::name(
                                   window_.renderer()->gpu().backend));
    ImGui::TextWrapped("%s", AboutBox::description);
    ImGui::Separator();
    ImGui::TextUnformatted(info.c_str());
    ImGui::Separator();
    ImGui::BeginDisabled();
    ImGui::TextWrapped("%s", AboutBox::notice);
    ImGui::EndDisabled();
    ImGui::Spacing();
    if (ImGui::Button("Copy version info")) {
        ImGui::SetClipboardText(info.c_str());
        retroeng::Log::info("Edit", "About: version info copied");
    }

    ImGui::SameLine();
    if (ImGui::Button("Close")) {
        about_.close();
    }
}

void AboutWindow::title_banner(ImDrawList* list, const ImVec2& min,
                               const ImVec2& max, float shade) {
    list->AddRectFilled(min, max, colour(0.0f, 0.0f, 0.0f, 1.0f));
    if (const std::optional<TitleTexture>& art = title_texture()) {
        // Cover: the picture scaled to fill the box, its middle kept (e.g.
        // 320 x 200 in a 16:9 window: top and bottom cut).
        const ImVec2 box(max.x - min.x, max.y - min.y);
        const float art_aspect =
            static_cast<float>(art->width) / static_cast<float>(art->height);
        const float box_aspect = box.x / std::max(box.y, 1.0f);
        const float u =
            art_aspect > box_aspect ? box_aspect / art_aspect : 1.0f;
        const float v =
            art_aspect > box_aspect ? 1.0f : art_aspect / box_aspect;
        const ImVec2 uv_min((1.0f - u) * 0.5f, (1.0f - v) * 0.5f);
        const ImVec2 uv_max(1.0f - uv_min.x, 1.0f - uv_min.y);
        const ImTextureRef picture(static_cast<ImTextureID>(
            retroeng::editor::ImGuiHost::texture_id(art->handle)));
        list->AddImage(picture, min, max, uv_min, uv_max);
    }

    list->AddRectFilled(min, max, colour(0.0f, 0.0f, 0.0f, shade));
}

const std::optional<AboutWindow::TitleTexture>& AboutWindow::title_texture() {
    if (title_tried_) {
        return title_art_;
    }

    title_tried_ = true;
    if (std::optional<TitleArtImage> art = TitleArt::load(*session_.data())) {
        title_art_ = TitleTexture{window_.renderer()->create_rgba_texture(
                                      art->width, art->height, art->rgba.data(),
                                      art->rgba.size(), false),
                                  art->width, art->height};
    } else {
        retroeng::Log::warn("Edit", std::string(menu::MenuLayout::title_image) +
                                        ": not in the data, no title art");
    }

    return title_art_;
}

}  // namespace skynet::editor
