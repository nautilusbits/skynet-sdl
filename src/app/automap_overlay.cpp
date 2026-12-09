#include "app/automap_overlay.h"

#include <limits>
#include <map>
#include <set>
#include <string>
#include <utility>

#include "retroeng/core/log.h"
#include "retroeng/core/math.h"
#include "retroeng/platform/gamepad_map.h"
#include "retroeng/platform/input.h"
#include "retroeng/render/renderer.h"

#include "app/frame_snapshot.h"
#include "formats/game_data.h"
#include "gameplay/campaign/campaign_controls.h"
#include "gameplay/campaign/game_session.h"
#include "gameplay/player/player_controller.h"
#include "render/level.h"
#include "ui/menu/menu_frame.h"
#include "ui/menu/menu_painter.h"

namespace skynet::app {

namespace {

using retroeng::Log;

/// The map's automap index: its meshes' models are loaded here, once each.
std::optional<automap::AutomapIndex> build_index(
    Level& level, const formats::GameData& data) {
    // The models stay for the length of the build; the index keeps their
    // boxes, not the models.
    std::map<std::string, formats::Model3D> models;
    std::set<std::string> missing;
    return automap::AutomapIndex::build(
        level.map(), [&data, &models, &missing](
                         const std::string& file) -> const formats::Model3D* {
            if (missing.count(file) != 0) {
                return nullptr;
            }
            auto found = models.find(file);
            if (found == models.end()) {
                std::optional<formats::Model3D> loaded =
                    data.load_model(file);
                if (!loaded) {
                    missing.insert(file);
                    return nullptr;
                }
                found = models.emplace(file, std::move(*loaded)).first;
            }
            return &found->second;
        });
}

}  // namespace

void AutomapOverlay::drop_level() {
    index_.reset();
    index_level_ = nullptr;
}

void AutomapOverlay::drop_data() {
    drop_level();
    view_.reset();
}

void AutomapOverlay::open(campaign::GameSession& session) {
    const player::PlayerView view = session.player().view(1.0f);
    screen_.open(view.eye, view.yaw,
                 player::PlayerController::direction(view.yaw, view.pitch));
}

AutomapOverlay::Step AutomapOverlay::frame(
    const Level* level, retroeng::platform::Input& input,
    const campaign::CampaignControls& controls,
    retroeng::render::Renderer& renderer, int window_height, float seconds) {
    if (!screen_.is_open()) {
        return Step::shut;
    }

    if (level == nullptr) {
        screen_.close();
        return Step::shut;
    }

    const menu::MenuFrame frame = menu::MenuFrame::for_canvas(
        renderer.canvas_width(), window_height);
    const retroeng::Vec2 canvas =
        renderer.canvas_point(input.pointer_x(), input.pointer_y());
    const retroeng::Vec2 dos = frame.to_dos(canvas);

    automap::AutomapInput automap_input;
    automap_input.keys = controls.automap_held(
        [&input](int action) { return input.is_down(action); });
    automap_input.close =
        input.was_pressed(controls.automap) ||
        input.was_pressed(controls.pause) ||
        input.was_pressed(retroeng::platform::MenuKey::Back);
    // The bar lights under a pointer that moved (DOS's cursor), not at a still
    // one.
    const bool clicked = input.was_clicked(retroeng::platform::Pointer::Left);
    if (input.pointer_moved() || clicked) {
        automap_input.pointer = dos;
    }
    automap_input.click = clicked;
    automap_input.held = input.is_held(retroeng::platform::Pointer::Left);
    screen_.update(automap_input, seconds);
    return screen_.is_open() ? Step::open : Step::closed;
}

void AutomapOverlay::prepare(Level& level, const formats::GameData& data) {
    if (&level == index_level_) {
        return;
    }

    index_ = build_index(level, data);
    index_level_ = &level;
}

void AutomapOverlay::mark_seen(Level& level, const formats::GameData& data,
                               campaign::GameSession& session,
                               const retroeng::Mat4& view_projection,
                               const retroeng::Vec3& eye) {
    if (screen_.is_open()) {
        return;
    }

    prepare(level, data);
    if (!index_.has_value()) {
        return;
    }

    // The game view's far clip (indoors none), as Level::draw has it.
    const float far = level.outdoor() || level.far_override.has_value()
                          ? level.far()
                          : std::numeric_limits<float>::max();
    index_->mark(session.seen(), view_projection, eye, far);
}

void AutomapOverlay::capture(FrameSnapshot& s) const {
    s.automap_open = s.level != nullptr && screen_.is_open();
    s.automap_orbit = screen_.camera().orbit();
    s.automap_pitch = screen_.camera().pitch();
    s.automap_distance = screen_.camera().distance();
    s.automap_heading = screen_.camera().heading();
    s.automap_target = screen_.camera().target();
    s.automap_hovered = static_cast<int>(screen_.hovered());
}

void AutomapOverlay::draw(const FrameSnapshot& s, Level& map,
                          const formats::GameData& data,
                          campaign::GameSession& session,
                          menu::MenuPainter& painter,
                          retroeng::render::Renderer& renderer) {
    if (!index_.has_value() || &map != index_level_) {
        index_ = build_index(map, data);
        index_level_ = &map;
    }
    if (!index_.has_value()) {
        return;
    }

    painter.use(std::nullopt);
    automap::AutomapScreen screen;
    screen.restore(s.automap_open, s.automap_orbit, s.automap_pitch,
                   s.automap_distance, s.automap_target, s.automap_heading,
                   s.automap_hovered);
    automap::AutomapView::draw_art(painter, screen);
    if (!view_) {
        view_ = std::make_unique<automap::AutomapView>(renderer, data);
    }
    Log::info("Automap", "entries " +
                             std::to_string(index_->entries().size()) +
                             ", seen " +
                             std::to_string(session.seen().count()) +
                             ", shown " +
                             std::to_string(index_
                                                ->shown(session.seen(),
                                                        screen.camera()
                                                            .target())
                                                .size()));
    const retroeng::render::RectF area = painter.screen().canvas(
        static_cast<float>(automap::AutomapView::window.x),
        static_cast<float>(automap::AutomapView::window.y),
        static_cast<float>(automap::AutomapView::window.width),
        static_cast<float>(automap::AutomapView::window.height));
    view_->draw_scene(map, session.behaviour(), screen, *index_,
                      session.seen(), area);
}

}  // namespace skynet::app
