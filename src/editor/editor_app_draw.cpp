// EditorApp's frame on the GPU: the shown level into the view target, what is
// drawn over it, and the present.

#include <algorithm>
#include <exception>

#include "retroeng/core/frame_capture.h"
#include "retroeng/core/log.h"
#include "retroeng/render/projection.h"
#include "retroeng/render/renderer.h"
#include "retroeng/render/view.h"
#include "editor/editor_app.h"
#include "editor/model_viewer.h"
#include "editor/view_area.h"
#include "editor/view_shot.h"
#include "render/level.h"

namespace skynet::editor {

namespace {

using retroeng::Mat4;
using retroeng::Vec4;

/// The window's own colour where no panel covers it.
constexpr Vec4 window_clear{0.06f, 0.06f, 0.07f, 1.0f};

}  // namespace

void EditorApp::draw(const std::optional<std::string>& screenshot,
                     const std::optional<std::string>& window_screenshot) {
    retroeng::render::Renderer& renderer = *window_.renderer();
    const Mat4 view = camera_.view();
    const bool lit = renderer.lighting().has_value();
    renderer.set_reversed_z(lit);
    const ViewArea area = viewport_.area();
    const float fov = camera_.field_of_view();
    const Mat4 projection =
        lit ? retroeng::render::projection::reversed_infinite(
                  fov, area.aspect(), EditorCamera::near_plane)
            : Mat4::create_perspective_field_of_view(fov, area.aspect(),
                                                     EditorCamera::near_plane,
                                                     EditorCamera::far_plane);
    Mat4 rotation = view;
    rotation.m[12] = 0.0f;
    rotation.m[13] = 0.0f;
    rotation.m[14] = 0.0f;
    Mat4 clip_to_direction;
    (rotation * projection).try_invert(clip_to_direction);

    Vec4 sky{0.0f, 0.0f, 0.0f, 1.0f};
    if (shown_.level()) {
        sky = draw_level(
            fov / std::max(static_cast<float>(area.pixels().height), 1.0f));
    }

    // View > Effects off leaves out the lamp posts' pools (and, with the level,
    // the flames and particles).
    const float seconds = capture_.seconds().value_or(
        static_cast<float>(SDL_GetTicks() % 1000000) / 1000.0f);
    shown_.effects().gather(renderer, shown_.level(), *session_.data(),
                            camera_.eye, seconds, nullptr, nullptr,
                            view_.effects);

    retroeng::render::View camera(view * projection, clip_to_direction,
                                  camera_.eye);
    retroeng::render::Lens lens;
    lens.view = view;
    lens.fov_y = fov;
    lens.aspect = area.aspect();
    lens.near = EditorCamera::near_plane;
    lens.far = EditorCamera::far_plane;
    camera.lens = lens;
    present(camera, sky, screenshot, window_screenshot);
}

Vec4 EditorApp::draw_level(float pixel) {
    shown_.follow_distance();
    const Vec4 sky = shown_.level()->sky_colour();
    shown_.draw(camera_.eye, pixel, capture_.ms());
    terrain_tools_.draw();
    markers_.draw();
    links_.draw();
    outlines_.draw();
    place_drag_.draw();
    transform_.draw();
    return sky;
}

void EditorApp::present(const retroeng::render::View& camera, const Vec4& sky,
                        const std::optional<std::string>& screenshot,
                        const std::optional<std::string>& window_shot) {
    viewport_.render(camera, sky);

    // The viewers' targets after the Viewport's: the point-light grid fits the
    // frame's first target.
    if (ModelViewer* const viewer = viewers_.made_model_viewer()) {
        viewer->render(shown_.level());
    }
    effects_.render();

    reveal_.show(viewport_.shown() ? ViewReady::Yes : ViewReady::No);
    window_.renderer()->present_no_scene(
        window_clear, window_shot ? window_shot : capture_.shot());
    reveal_.close_splash();
    retroeng::FrameCapture::mirror(window_shot, capture_.shot());
    // The MCP screenshot tools' callers: the view target's picture, once.
    mcp_shots_.take();

    // The view's shot, from the target's picture just presented (wherever its
    // window is, a window of its own included).
    if (screenshot) {
        save_view(*screenshot);
    }
    if (window_shot) {
        retroeng::Log::info("Edit",
                            "Screenshot: " + *window_shot + " (the window)");
    }
}

void EditorApp::save_view(const std::string& path) {
    if (!viewport_.shown()) {
        retroeng::Log::error(
            "Edit", "Screenshot " + path + ": the Viewport is not shown");
        return;
    }

    const ViewPicture picture = viewport_.capture();
    try {
        view_shot::write_bmp(path, picture.width, picture.height, picture.rgba);
        retroeng::Log::info("Edit", "Screenshot: " + path + " (the view, " +
                                        std::to_string(picture.width) + " x " +
                                        std::to_string(picture.height) + ")");
    } catch (const std::exception& e) {
        retroeng::Log::error("Edit", "Screenshot " + path + ": " + e.what());
    }
}

}  // namespace skynet::editor
