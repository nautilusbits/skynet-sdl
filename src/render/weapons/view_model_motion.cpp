#include "render/weapons/view_model_motion.h"

#include <algorithm>
#include <cmath>

#include "gameplay/hud/hud_layout.h"
#include "render/weapons/view_model_models.h"

namespace skynet::weapons {

namespace {

constexpr float degrees = 3.14159265358979323846f / 180.0f;

/// The move for a `lift`: up or down, and sideways along the line of `shot`
/// (the muzzle offset, x right, y down) to the view centre, so the shot still
/// leaves the barrel. A line flatter than max_slide keeps the gun in place.
retroeng::Vec3 lift_move(float lift, retroeng::Vec2 shot) {
    if (shot.y > 0.0f && shot.x > shot.y * ViewModelMotion::max_slide) {
        return retroeng::Vec3{};
    }

    return retroeng::Vec3{shot.y > 0.0f ? -lift * shot.x / shot.y : 0.0f, lift,
                          0.0f};
}

}  // namespace

const ViewModelMotion::Input& ViewModelMotion::rest() {
    static const Input value{-1.0f, 0.0f, 0.0f, false};
    return value;
}

ViewModelMotion::Frame ViewModelMotion::Frame::reference() {
    return of(640, 480, hud::HudStyle::Classic,
              std::tan(35.0f * degrees));
}

ViewModelMotion::Frame ViewModelMotion::Frame::of(int width, int height,
                                                  hud::HudStyle style,
                                                  float tan_half_fov_y) {
    Frame frame;
    const int lines = std::max(height, 1);
    frame.aspect = static_cast<float>(width) / static_cast<float>(lines);
    frame.gap = static_cast<float>(height - hud::panel_pixels(width, height, style)) /
                (2.0f * static_cast<float>(lines));
    frame.tan_half_fov_y = tan_half_fov_y;
    return frame;
}

float ViewModelMotion::kick(float fire) {
    if (!(fire > 0.0f) || fire >= 1.0f) {
        return 0.0f;
    }

    if (fire < kick_peak) {
        return fire / kick_peak;
    }

    const float u = 1.0f - (fire - kick_peak) / (1.0f - kick_peak);
    return u * u;
}

float ViewModelMotion::panel_lift(const Frame& frame, float depth) {
    return (Frame::reference().gap - frame.gap) * 2.0f *
           std::max(depth, 0.0f) * frame.tan_half_fov_y;
}

bool ViewModelMotion::flashes(int frame, float fire, bool melee) {
    return !melee &&
           (frame == 1 ||
            (frame == 0 && fire >= 0.0f && fire < one_frame_flash));
}

retroeng::Mat4 ViewModelMotion::local(
    const weapons::ViewModelSidecar& sidecar,
    const std::pair<retroeng::Vec3, retroeng::Vec3>& box, const Input& input,
    const Frame& frame, retroeng::Vec2 shot) {
    using retroeng::Mat4;
    using retroeng::Vec3;

    const retroeng::Vec3 offset =
        sidecar.offset_wide.has_value()
            ? sidecar.offset_for(frame.aspect)
            : sidecar.offset + lift_move(panel_lift(frame, -sidecar.offset.z),
                                         shot);

    const Vec3 min = box.first;
    const Vec3 max = box.second;
    const Vec3 size = max - min;
    const float longest = std::max(size.x, std::max(size.y, size.z));
    const float scale = sidecar.scale > 0.0f
                            ? sidecar.scale
                            : longest > 1e-6f ? fit_length / longest : 1.0f;
    const Mat4 turn = Mat4::create_rotation_x(sidecar.rotation.x * degrees) *
                      Mat4::create_rotation_y(sidecar.rotation.y * degrees) *
                      Mat4::create_rotation_z(sidecar.rotation.z * degrees);

    // Pitch up lifts the muzzle (-Z towards +Y); yaw left turns it towards -X.
    float pitch = 0.0f;
    float yaw = 0.0f;
    Vec3 move{};
    if (input.melee) {
        // The swing: across to the left and down, and back.
        const float a = input.fire > 0.0f && input.fire < 1.0f
                            ? std::sin(3.14159265358979323846f * input.fire)
                            : 0.0f;
        yaw = sidecar.swing * 0.6f * a;
        pitch = -sidecar.swing * 0.5f * a;
        move = Vec3{-6.0f, -2.0f, -4.0f} * a;
    } else {
        const float k = kick(input.fire);
        pitch = sidecar.recoil_pitch * k;
        move.z += sidecar.recoil_back * k;
    }

    move.y -= dip_drop * std::clamp(input.throw_dip, 0.0f, 1.0f);
    if (sidecar.sway > 0.0f) {
        move = move + Vec3{std::sin(input.clock * 1.3f),
                           0.5f * std::sin(input.clock * 2.6f), 0.0f} *
                          sidecar.sway;
    }

    // The model centred, sized and turned; the motion's turn about the pivot
    // there.
    const Vec3 centre = (min + max) * 0.5f;
    const Mat4 placed = Mat4::create_translation(-centre) *
                        Mat4::create_scale(scale) * turn;
    const Vec3 pivot = sidecar.pivot.has_value()
                           ? placed.transform_point(*sidecar.pivot)
                           : Vec3{};
    return placed * Mat4::create_translation(-pivot) *
           Mat4::create_rotation_x(pitch * degrees) *
           Mat4::create_rotation_y(yaw * degrees) *
           Mat4::create_translation(pivot + offset + move);
}

}  // namespace skynet::weapons
