#pragma once

// Port of SkyNet.Edit/ViewerTarget.cs: a ViewTarget drawn into and shown as an
// ImGui picture, with the camera the viewers orbit around it. Every viewer
// keeps one; a frame draws it and the next panel shows it.

#include <optional>

#include "retroeng/core/math.h"
#include "retroeng/platform/display.h"
#include "retroeng/render/view.h"
#include "retroeng/render/view_target.h"

namespace retroeng::render {
class Renderer;
struct TargetScene;
}

namespace skynet::editor {

class ViewerTarget {
public:
    /// Where a viewer's subject stands (far from any level).
    static const retroeng::Vec3& place();

    explicit ViewerTarget(retroeng::render::Renderer& renderer);
    ~ViewerTarget();

    ViewerTarget(const ViewerTarget&) = delete;
    ViewerTarget& operator=(const ViewerTarget&) = delete;

    /// Whether a picture was drawn and waits to be shown.
    bool shown() const { return shown_; }

    /// The picture's width over its height (at least 1).
    float aspect() const;

    /// The picture at the cursor, sized `size`, shown when the last frame drew
    /// it; then the pixels it takes.
    void picture(const char* id, const retroeng::Vec2& size);

    /// Opens the target's own content: what is drawn until end() goes into it
    /// through `view` over `backdrop`, lit and fogged by `scene` alone (not the
    /// frame's). False (nothing opened) while the window did not show the
    /// picture; then the next Picture shows it.
    bool begin(const retroeng::render::View& view,
               const retroeng::Vec4& backdrop,
               const retroeng::render::TargetScene& scene);

    /// Closes the content begin() opened: later draws go to the frame's scene.
    void end();

    /// The camera `eye` looks at `centre` from, `fov` in radians, with the
    /// lens the target's own point lights are binned through.
    retroeng::render::View camera(const retroeng::Vec3& eye,
                                  const retroeng::Vec3& centre, float fov,
                                  float near_plane, float far_plane) const;

    /// Frees the picture (the viewer closes).
    void release();

private:
    retroeng::render::Renderer* renderer_;
    std::optional<retroeng::render::ViewTarget> target_;
    /// The target was drawn (its picture is current); the area's pixels as of
    /// the last window frame.
    bool drawn_ = false;
    retroeng::platform::Resolution pixels_;
    bool shown_ = false;
};

}  // namespace skynet::editor
