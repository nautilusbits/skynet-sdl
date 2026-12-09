#include "editor/viewer_target.h"

#include <algorithm>
#include <cmath>

#include <imgui.h>

#include "retroeng/editor/imgui_host.h"
#include "retroeng/render/frame_packet.h"
#include "retroeng/render/renderer.h"
#include "editor/view_area.h"

namespace skynet::editor {

const retroeng::Vec3& ViewerTarget::place() {
    static const retroeng::Vec3 point{1000000.0f, 0.0f, 0.0f};
    return point;
}

ViewerTarget::ViewerTarget(retroeng::render::Renderer& renderer)
    : renderer_(&renderer) {}

ViewerTarget::~ViewerTarget() { release(); }

float ViewerTarget::aspect() const {
    return static_cast<float>(pixels_.width) /
           static_cast<float>(std::max(pixels_.height, 1));
}

void ViewerTarget::picture(const char* id, const retroeng::Vec2& size) {
    const ImVec2 at = ImGui::GetCursorScreenPos();
    if (drawn_ && target_) {
        const ImTextureRef picture(static_cast<ImTextureID>(
            retroeng::editor::ImGuiHost::texture_id(target_->texture())));
        ImGui::GetWindowDrawList()->AddImage(
            picture, at, ImVec2(at.x + size.x, at.y + size.y));
    }
    ImGui::InvisibleButton(id, ImVec2(size.x, size.y));

    const ImGuiViewport* viewport = ImGui::GetWindowViewport();
    const float scale = viewport != nullptr ? viewport->FramebufferScale.x : 1.0f;
    pixels_ = ViewArea{retroeng::Vec2{at.x, at.y}, size,
                       scale > 0.0f ? scale : 1.0f}
                  .pixels();
    shown_ = true;
}

bool ViewerTarget::begin(const retroeng::render::View& view,
                         const retroeng::Vec4& backdrop,
                         const retroeng::render::TargetScene& scene) {
    if (!shown_) {
        return false;
    }
    if (!target_) {
        target_.emplace(renderer_->create_view_target(pixels_));
    }
    target_->set_size(pixels_);
    renderer_->begin_target(*target_, view, backdrop, scene);
    drawn_ = true;
    shown_ = false;
    return true;
}

void ViewerTarget::end() { renderer_->end_target(); }

retroeng::render::View ViewerTarget::camera(
    const retroeng::Vec3& eye, const retroeng::Vec3& centre, float fov,
    float near_plane, float far_plane) const {
    const retroeng::Mat4 look = retroeng::Mat4::create_look_at(
        eye, centre, retroeng::Vec3{0.0f, 1.0f, 0.0f});
    retroeng::Mat4 projection =
        retroeng::Mat4::create_perspective_field_of_view(
            fov, aspect(), near_plane, far_plane);
    if (renderer_->reversed_z()) {
        projection(2, 2) = near_plane / (far_plane - near_plane);
        projection(3, 2) = near_plane * far_plane / (far_plane - near_plane);
    }

    retroeng::Mat4 without_translation = look;
    without_translation(3, 0) = 0.0f;
    without_translation(3, 1) = 0.0f;
    without_translation(3, 2) = 0.0f;
    retroeng::render::View view(look * projection,
                                (without_translation * projection).inverted(),
                                eye);
    // The lens: the target's own point lights (ViewerStudio) are binned
    // through it.
    view.lens = retroeng::render::Lens{look, fov, aspect(), near_plane,
                                       far_plane};
    return view;
}

void ViewerTarget::release() {
    if (target_) {
        renderer_->destroy(*target_);
        target_.reset();
    }
    drawn_ = false;
    shown_ = false;
}

}  // namespace skynet::editor
