#pragma once

// The 3D view's fly camera: the right mouse held looks, WASD moves, Q/E down
// and up. World units, radians.

#include <optional>

#include "retroeng/core/math.h"
#include "retroeng/editor/picking.h"

namespace retroeng::platform {
class Window;
}

namespace skynet::editor {

class EditorPrefs;
class Viewport;
struct ViewArea;

class EditorCamera {
public:
    /// The view's near and far planes, the fly camera's fast factor and its
    /// look per pixel (radians), as the C# constants.
    static constexpr float near_plane = 1.0f;
    static constexpr float far_plane = 100000.0f;
    static constexpr float fast_factor = 4.0f;
    static constexpr float look_per_pixel = 0.004f;

    /// A camera the editor puts the view at: an instance's player start.
    struct Place {
        retroeng::Vec3 eye;
        float yaw = 0.0f;
        float pitch = 0.0f;
    };

    explicit EditorCamera(const EditorPrefs& prefs) : prefs_(prefs) {}

    void fly(double dt, Viewport& viewport, retroeng::platform::Window& window);

    retroeng::Vec3 forward() const;
    retroeng::Mat4 view() const;
    /// The vertical field of view (radians) from the preferences.
    float field_of_view() const;
    /// The ray through a point of the viewport.
    retroeng::editor::PickRay ray(const ViewArea& area,
                                  const retroeng::Vec2& point) const;

    /// At the shown instance's player start (none: it stays).
    void to_start();
    /// A little back from `target` and above it, looking at it.
    void fly_to(const retroeng::Vec3& target);

    retroeng::Vec3 eye;
    float yaw = 0.0f;
    float pitch = 0.0f;
    std::optional<Place> start;

private:
    const EditorPrefs& prefs_;
};

}  // namespace skynet::editor
