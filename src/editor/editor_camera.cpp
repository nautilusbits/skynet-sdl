#include "editor/editor_camera.h"

#include <algorithm>
#include <cmath>

#include "retroeng/platform/window.h"
#include "editor/editor_prefs.h"
#include "editor/view_area.h"
#include "editor/viewport.h"
#include "gameplay/player/player_controller.h"

namespace skynet::editor {

namespace {

using retroeng::Mat4;
using retroeng::Vec2;
using retroeng::Vec3;

float clamp_pitch(float value) {
    return std::clamp(value, -EditorPrefs::max_pitch, EditorPrefs::max_pitch);
}

}  // namespace

void EditorCamera::fly(double dt, Viewport& viewport,
                       retroeng::platform::Window& window) {
    float mx = 0.0f;
    float my = 0.0f;
    const SDL_MouseButtonFlags buttons = SDL_GetRelativeMouseState(&mx, &my);
    const bool look = viewport.looking((buttons & SDL_BUTTON_RMASK) != 0);
    window.capture_mouse(look ? retroeng::platform::Capture::On
                              : retroeng::platform::Capture::Off);
    if (look) {
        const float per_pixel = look_per_pixel * prefs_.mouse_sensitivity;
        yaw -= mx * per_pixel;
        pitch = clamp_pitch(pitch - (prefs_.invert_y ? -my : my) * per_pixel);
    }

    if (!viewport.keys() || !look) {
        return;
    }

    int num_keys = 0;
    const bool* keys = SDL_GetKeyboardState(&num_keys);
    const auto held = [keys, num_keys](SDL_Scancode code) {
        return static_cast<int>(code) < num_keys && keys[code];
    };

    const Vec3 ahead = forward();
    const Vec3 right = retroeng::cross(ahead, Vec3::unit_y()).normalized();
    Vec3 move;
    if (held(SDL_SCANCODE_W)) {
        move += ahead;
    }
    if (held(SDL_SCANCODE_S)) {
        move -= ahead;
    }
    if (held(SDL_SCANCODE_D)) {
        move += right;
    }
    if (held(SDL_SCANCODE_A)) {
        move -= right;
    }
    if (held(SDL_SCANCODE_E)) {
        move += Vec3::unit_y();
    }
    if (held(SDL_SCANCODE_Q)) {
        move -= Vec3::unit_y();
    }
    if (move.length_squared() > 0.0f) {
        const bool fast =
            held(SDL_SCANCODE_LSHIFT) || held(SDL_SCANCODE_RSHIFT);
        eye += move.normalized() * prefs_.camera_speed *
               (fast ? fast_factor : 1.0f) * static_cast<float>(dt);
    }
}

Vec3 EditorCamera::forward() const {
    return player::PlayerController::direction(yaw, pitch);
}

Mat4 EditorCamera::view() const {
    return Mat4::create_look_at(eye, eye + forward(), Vec3::unit_y());
}

float EditorCamera::field_of_view() const {
    return prefs_.field_of_view * 3.14159265358979323846f / 180.0f;
}

retroeng::editor::PickRay EditorCamera::ray(const ViewArea& area,
                                            const Vec2& point) const {
    return area.ray(view(), field_of_view(), point);
}

void EditorCamera::to_start() {
    if (start) {
        eye = start->eye;
        yaw = start->yaw;
        pitch = start->pitch;
    }
}

void EditorCamera::fly_to(const Vec3& target) {
    const Vec3 back = player::PlayerController::direction(yaw, 0.0f) * 400.0f;
    eye = target - back + Vec3{0.0f, 250.0f, 0.0f};
    const Vec3 to = target - eye;
    pitch = std::atan2(to.y, Vec2{to.x, to.z}.length());
}

}  // namespace skynet::editor
