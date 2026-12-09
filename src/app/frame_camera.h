#pragma once

// The frame's camera (AppHost.Render.cs): the soldier's interpolated eye and
// view, the vehicle's seat, the death view, the torpedo ride or the rocket's
// eye, through the projection about the DOS view centre.


#include <optional>

#include "retroeng/core/math.h"
#include "retroeng/render/stereo.h"

#include "app/camera_path.h"

namespace retroeng::platform {
class Window;
}
namespace retroeng::render {
class Renderer;
}
namespace skynet {
class Level;
}
namespace skynet::campaign {
class GameSession;
}
namespace skynet::net {
class DmGame;
}
namespace skynet::vehicles {
class VehicleRig;
}

namespace skynet::app {

struct FrameSnapshot;
class StereoView;

struct FrameCamera {
    /// A full-screen menu hides the game: the camera is still made (the menus
    /// still draw in stereo), but nothing of the map is drawn.
    bool covered = false;
    retroeng::Vec3 eye{};
    retroeng::Vec4 sky{0.0f, 0.0f, 0.0f, 1.0f};
    retroeng::render::FrameViews views;
    /// The torpedo ride: the weapon and panel are not drawn while it runs.
    bool riding = false;
    /// The debug overlay's pointer is placed through it.
    retroeng::Mat4 view_projection = retroeng::Mat4::identity();

    /// The camera's field of view (70 degrees vertical), radians.
    static float field_of_view();
};

/// What a camera is made from.
struct CameraScene {
    campaign::GameSession& session;
    vehicles::VehicleRig& vehicles;
    /// Null: no deathmatch.
    net::DmGame* dm = nullptr;
    retroeng::platform::Window& window;
    const retroeng::render::Renderer& renderer;
    const StereoView& stereo;
    const Level& level;
    /// The mouse motion the next tick takes, drawn now (#51).
    retroeng::Vec2 look;
    /// --camera-path's pose this frame: it takes the view (the frame's
    /// centre, not DOS's).
    std::optional<CameraPose> path;
};

/// `camera` made for frame `s` (its size, HUD style, stereo and depth),
/// `alpha` of the way to the next tick.
void catch_camera(FrameCamera& camera, const FrameSnapshot& s, float alpha,
                  const CameraScene& scene);

}  // namespace skynet::app
