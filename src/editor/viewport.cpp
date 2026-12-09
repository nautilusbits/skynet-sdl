#include "editor/viewport.h"

#include <algorithm>
#include <cstddef>
#include <exception>

#include <imgui.h>

#include "retroeng/editor/imgui_host.h"
#include "retroeng/platform/display.h"
#include "retroeng/render/renderer.h"
#include "retroeng/render/view.h"
#include "editor/editor_camera.h"
#include "editor/editor_options.h"
#include "editor/editor_window.h"
#include "editor/view_gizmo.h"
#include "editor/view_shot.h"

namespace skynet::editor {

using retroeng::Vec2;

Viewport::Viewport(const EditorOptions& options, EditorWindow& window)
    : options_(options),
      window_(window),
      view_target_(retroeng::render::TextureHandle{},
                   retroeng::platform::Resolution{1, 1}) {}

void Viewport::make_target() {
    view_target_ = window_.renderer()->create_view_target(area().pixels());
}

void Viewport::draw(std::uint32_t home, const EditorCamera& camera) {
    const ImGuiCond cond = window_.imgui()->layout_reset()
                               ? ImGuiCond_Always
                               : ImGuiCond_FirstUseEver;
    ImGui::SetNextWindowDockID(home, cond);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    const bool open = ImGui::Begin(
        title, nullptr,
        ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse |
            ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoBackground);
    ImGui::PopStyleVar();
    view_shown_ = open;
    view_hovered_ = false;
    view_focused_ = false;
    if (open) {
        const ImVec2 min = ImGui::GetCursorScreenPos();
        ImVec2 size = ImGui::GetContentRegionAvail();
        size.x = std::max(size.x, 1.0f);
        size.y = std::max(size.y, 1.0f);
        view_clicked_ |= ImGui::InvisibleButton(
            "##view", size, ImGuiButtonFlags_MouseButtonLeft);
        view_hovered_ = ImGui::IsItemHovered(
            ImGuiHoveredFlags_AllowWhenBlockedByActiveItem);
        view_focused_ = ImGui::IsWindowFocused();
        const ImGuiViewport* viewport = ImGui::GetWindowViewport();
        const float scale =
            viewport != nullptr && viewport->FramebufferScale.x > 0.0f
                ? viewport->FramebufferScale.x
                : 1.0f;
        view_area_.min = Vec2{min.x, min.y};
        view_area_.size = Vec2{size.x, size.y};
        view_area_.scale = scale;
        const ImTextureRef picture(static_cast<ImTextureID>(
            retroeng::editor::ImGuiHost::texture_id(view_target_.texture())));
        ImGui::GetWindowDrawList()->AddImage(
            picture, min, ImVec2(min.x + size.x, min.y + size.y));
        ViewGizmo::draw(*ImGui::GetWindowDrawList(), view_area_, camera.yaw,
                        camera.pitch);
        draw_box();
    }
    box_.reset();
    ImGui::End();
}

void Viewport::render(const retroeng::render::View& camera,
                      const retroeng::Vec4& sky) {
    if (!view_shown_) {
        return;
    }
    try {
        view_target_.set_size(area().pixels());
    } catch (const std::exception&) {
        // A degenerate window: keep the size it had.
    }
    window_.renderer()->draw_view(view_target_, camera, sky);
}

ViewPicture Viewport::capture() {
    ViewPicture picture;
    window_.renderer()->capture(
        view_target_, [&picture](int w, int h, const std::uint8_t* pixels) {
            picture.width = w;
            picture.height = h;
            picture.rgba.assign(pixels,
                                pixels + static_cast<std::size_t>(w) *
                                             static_cast<std::size_t>(h) * 4);
        });
    view_shot::opaque(picture.rgba);
    return picture;
}

ViewArea Viewport::area() const {
    if (view_area_.size.x >= 1.0f) {
        return view_area_;
    }
    ViewArea area;
    area.size = Vec2{static_cast<float>(options_.width),
                     static_cast<float>(options_.height)};
    return area;
}

Vec2 Viewport::mouse() const {
    const ImVec2 mouse = ImGui::GetIO().MousePos;
    return area().local(Vec2{mouse.x, mouse.y});
}

bool Viewport::keys() const {
    return window_.imgui() != nullptr && !window_.imgui()->wants_text() &&
           (view_hovered_ || view_focused_ ||
            !window_.imgui()->wants_keyboard());
}

void Viewport::draw_box() {
    if (!box_) {
        return;
    }

    // A faint fill under its outline, in the view's own coordinates.
    constexpr std::uint32_t fill_alpha = 0x30000000u;
    constexpr std::uint32_t rgb = 0x00FFFFFFu;
    const ImVec2 a(view_area_.min.x + box_->min.x,
                   view_area_.min.y + box_->min.y);
    const ImVec2 b(view_area_.min.x + box_->max.x,
                   view_area_.min.y + box_->max.y);
    ImDrawList& list = *ImGui::GetWindowDrawList();
    list.AddRectFilled(a, b, (box_->colour & rgb) | fill_alpha);
    list.AddRect(a, b, box_->colour, 0.0f, 0, 1.5f);
}

bool Viewport::looking(bool right_down) {
    looking_ = right_down && (looking_ || view_hovered_);
    return looking_;
}

}  // namespace skynet::editor
