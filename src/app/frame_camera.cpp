#include "app/frame_camera.h"

#include <cmath>
#include <optional>

#include "retroeng/platform/window.h"
#include "retroeng/render/projection.h"
#include "retroeng/render/renderer.h"
#include "retroeng/render/view.h"

#include "app/frame_snapshot.h"
#include "app/stereo_view.h"
#include "core/view_matrix.h"
#include "gameplay/campaign/game_session.h"
#include "gameplay/hud/ui_metrics.h"
#include "gameplay/player/player_controller.h"
#include "gameplay/vehicles/vehicle_controller.h"
#include "gameplay/vehicles/vehicle_rig.h"
#include "gameplay/weapons/weapon_system.h"
#include "net/dm_game.h"
#include "render/level.h"
#include "render/scene_depth.h"
#include "ui/hud/dos_hud.h"
#include "world/missions/torpedo_ride.h"

namespace skynet::app {

namespace {

using campaign::GameSession;
using hud::DosHud;
using missions::TorpedoRide;
using retroeng::Mat4;
using retroeng::Vec2;
using retroeng::Vec3;
using retroeng::Vec4;
using retroeng::render::FrameViews;
using retroeng::render::Lens;
using retroeng::render::View;

// AppHost.cs's camera: a 70 degree vertical field of view and SceneDepth's
// planes; the DOS view centre sits above the panel.
constexpr float field_of_view = 70.0f * 3.14159265358979323846f / 180.0f;
// G6: near 4 for depth precision (#72).
constexpr float near_plane = SceneDepth::near_plane;
constexpr float far_plane = SceneDepth::far_plane;

/// The view's matrix, its eye into `camera`.
Mat4 eye_view(FrameCamera& camera, float alpha, const CameraScene& scene) {
    GameSession& game = scene.session;

    // A fly-through: the path's eye and view, whatever the soldier does.
    if (scene.path) {
        const float degrees = 3.14159265358979323846f / 180.0f;
        camera.eye = scene.path->eye;
        const Vec3 ahead = player::PlayerController::direction(
            scene.path->yaw * degrees, scene.path->pitch * degrees);
        return view_along(camera.eye, ahead, Vec3{0.0f, 1.0f, 0.0f});
    }

    // The soldier's interpolated eye and view.
    // Late look (#51): the mouse motion the next tick takes, drawn now.
    const player::PlayerView body = game.player().view(alpha, scene.look);
    Vec3& eye = camera.eye;
    eye = body.eye;
    Mat4 view_matrix = body.view;

    // A shot's recoil moves the view back along it (0x117acc), the body
    // stays.
    const Vec3 recoil = game.weapons().recoil();
    if (recoil.length_squared() > 0.0f) {
        eye += recoil;
        view_matrix = view_along(
            eye, player::PlayerController::direction(body.yaw, body.pitch),
            Vec3{0.0f, 1.0f, 0.0f});
    }

    // A vehicle drives the eye (noclip flies the body's own).
    if (scene.vehicles.riding() && !game.player().noclip) {
        const vehicles::VehicleView seat =
            scene.vehicles.controller().view(alpha, scene.look);
        eye = seat.eye;
        view_matrix = seat.view;
    } else if (scene.dm != nullptr && scene.dm->death_view() > 0.0f) {
        // The deathmatch's death view (fly_camera.gd's begin_death_view):
        // the eye sinks to the floor, the head tips over and looks along
        // the ground until the server's respawn.
        const net::DmScreen::DeathPose pose =
            scene.dm->death_pose(game.player().eye, body.pitch);
        eye.y += pose.eye - game.player().eye;
        const Vec3 ahead = player::PlayerController::direction(
            body.yaw, pose.pitch);
        const Vec3 up = Mat4::create_from_quaternion(
                            retroeng::create_from_axis_angle(ahead,
                                                             pose.roll))
                            .transform_direction(Vec3{0.0f, 1.0f, 0.0f});
        view_matrix = view_along(eye, ahead, up);
    }

    const TorpedoRide* torpedo = game.torpedo();
    camera.riding = torpedo != nullptr &&
                    torpedo->phase() == TorpedoRide::RidePhase::Swim;
    if (camera.riding) {
        // The torpedo ride: the view leaves the body along the flight line,
        // rolling about it.
        eye = torpedo->view();
        const Vec3 up = Mat4::create_from_quaternion(
                            retroeng::create_from_axis_angle(
                                torpedo->direction(), torpedo->roll()))
                            .transform_direction(Vec3{0.0f, 1.0f, 0.0f});
        view_matrix = view_along(eye, torpedo->direction(), up);
    } else if (const std::optional<weapons::RocketEye> rocket =
                   game.weapons().rocket_eye();
               rocket.has_value()) {
        // The rocket eye: the camera rides behind the rocket, the soldier
        // keeps his own look.
        eye = rocket->eye;
        view_matrix = view_along(eye, rocket->forward, Vec3{0.0f, 1.0f, 0.0f});
    }
    return view_matrix;
}

}  // namespace

float FrameCamera::field_of_view() { return app::field_of_view; }

void catch_camera(FrameCamera& camera, const FrameSnapshot& s, float alpha,
                  const CameraScene& scene) {
    const int height = s.height;
    Mat4 view_matrix = eye_view(camera, alpha, scene);

    // Head tracking, decoupled: the head looks off the body's aim (the
    // camera alone turns).
    view_matrix = scene.window.head_look().apply(view_matrix);

    // AppHost.Render.cs: an eye of the full side-by-side layout has half
    // the frame's width.
    const float aspect =
        scene.renderer.aspect_ratio() * s.stereo.eye_aspect();
    // Mono below 4:3 sees more down, not less across (stereo keeps its
    // lens-tuned field).
    const float fov =
        s.stereo.is_stereo()
            ? field_of_view
            : hud::UiMetrics::fov_y(field_of_view, aspect);
    Mat4 projection =
        s.reversed_z
            ? retroeng::render::projection::reversed_infinite(
                  fov, aspect, near_plane)
            : Mat4::create_perspective_field_of_view(
                  fov, aspect, near_plane, far_plane);
    // The projection's centre moves up to the DOS view centre, the view's
    // rotation (translation removed) times that projection inverted gives
    // clip space to world directions, and the eye's view times the
    // projection draws it.
    // DOS centres the view above the panel: (160, 80) of its 320 x 200
    // screen, where the crosshair is drawn (the MODERN HUD has no panel:
    // the frame's centre).
    float shift_y = 0.0f;
    if (height > 0 && !scene.path) {
        const Vec2 centre =
            DosHud::view_centre(s.width, height, s.hud_style);
        shift_y = 1.0f - 2.0f * centre.y / static_cast<float>(height);
        projection.m[9] = -shift_y;
    }

    Mat4 rotation = view_matrix;
    rotation.m[12] = 0.0f;
    rotation.m[13] = 0.0f;
    rotation.m[14] = 0.0f;
    Mat4 clip_to_direction;
    if (!(rotation * projection).try_invert(clip_to_direction)) {
        clip_to_direction = Mat4::zero();
    }
    camera.view_projection = view_matrix * projection;
    View view(camera.view_projection, clip_to_direction, camera.eye);
    camera.sky = camera.covered ? Vec4{0.0f, 0.0f, 0.0f, 1.0f}
                                : scene.level.sky_colour();

    // The point lights' grid covers the shifted view with a symmetric
    // frustum (taller, as wide).
    const Lens lens{
        view_matrix,
        retroeng::render::projection::covering_fov_y(fov, shift_y),
        scene.renderer.aspect_ratio() / (1.0f + std::fabs(shift_y)),
        near_plane, far_plane};
    if (s.stereo.is_stereo()) {
        camera.views = scene.stereo.rig().views(
            view_matrix, projection, camera.eye, s.stereo, lens);
    } else {
        view.lens = lens;
        camera.views = FrameViews::mono(view);
    }
}

}  // namespace skynet::app
