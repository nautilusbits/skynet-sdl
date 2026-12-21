#include "app/dev_overlay.h"

#include <utility>

#include "retroeng/platform/input.h"
#include "retroeng/platform/window.h"
#include "retroeng/render/bitmap_font.h"
#include "retroeng/render/gpu_backend.h"
#include "retroeng/render/overlay_view.h"

#include "app/app_format.h"
#include "app/frame_snapshot.h"
#include "app/options.h"
#include "gameplay/campaign/game_session.h"
#include "gameplay/player/player_controller.h"
#include "gameplay/vehicles/vehicle_controller.h"
#include "gameplay/vehicles/vehicle_rig.h"
#include "gameplay/weapons/weapon_system.h"
#include "render/level.h"
#include "settings/menu_settings.h"
#include "ui/devtools/game_samples.h"
#include "ui/devtools/objective_pointer.h"

namespace skynet::app {

namespace {

using campaign::GameSession;
using retroeng::devtools::DevDisplays;
using retroeng::devtools::DisplayState;
using retroeng::devtools::OverlaySample;
using retroeng::devtools::OverlayTarget;
using retroeng::devtools::OverlayText;
using retroeng::devtools::SystemSample;
using retroeng::devtools::ZoneTiming;
using retroeng::render::OverlayView;

// A display on or off as the engine takes it.
DisplayState state_of(bool on) { return on ? DisplayState::On : DisplayState::Off; }

/// What he rides (AppHost.Render.cs's `ride`).
std::string ride_of(GameSession& gs, const vehicles::VehicleRig& rig) {
    constexpr float degrees = 57.295779513082320876f;
    if (rig.riding()) {
        const vehicles::VehicleController& car = rig.controller();
        if (car.mode() == missions::VehicleMode::Jeep) {
            return "jeep: body yaw " + whole(car.car_yaw * degrees) + ", gun " +
                   whole(car.aim_yaw * degrees) + "/" +
                   whole(car.aim_pitch * degrees) + ", speed " +
                   whole(car.speed);
        }
        return "HK: speed " + whole(car.speed);
    }
    return devtools::GameSamples::ride(gs);
}

devtools::PlayerSample player_of(const DevScene& scene) {
    GameSession& gs = scene.session;
    devtools::PlayerSample player = devtools::GameSamples::player(gs);
    player.vehicle = ride_of(gs, scene.vehicles);
    player.view = "far " + whole(scene.level->far()) + " cue " +
                  whole(scene.level->cue_start()) +
                  (scene.far_override ? " (far override)" : "");
    return player;
}

SystemSample system_of(const DevScene& scene) {
    const retroeng::render::GpuInfo& gpu = scene.renderer.gpu();
    SystemSample system;
    system.device = gpu.device;
    system.backend = retroeng::render::gpu_backends::name(gpu.backend);
    system.driver = gpu.driver_version;
    system.width = scene.window.width();
    system.height = scene.window.height();
    const retroeng::platform::Fullscreen fullscreen = scene.window.fullscreen();
    system.window_mode =
        fullscreen == retroeng::platform::Fullscreen::Desktop
            ? "borderless"
            : fullscreen == retroeng::platform::Fullscreen::Exclusive
                  ? "fullscreen"
                  : "windowed";
    system.vsync = scene.renderer.vsync() != retroeng::render::VSync::Off;
    return system;
}

}  // namespace

DevOverlay::DevOverlay(const Options& options, settings::MenuSettings& settings,
                       const std::string& settings_path)
    : options_(options), settings_(settings), settings_path_(settings_path) {}

DevOverlay::~DevOverlay() = default;

void DevOverlay::start() {
    // Under --freeze neither: their numbers change from run to run.
    displays_.restore(
        state_of(!options_.freeze && (settings_.show_fps || options_.fps)),
        state_of(!options_.freeze &&
                 (settings_.debug_overlay || options_.debug_overlay)));
    applied_show_fps_ = settings_.show_fps;
    pointer_ = std::make_unique<devtools::ObjectivePointer>();
    displays_.changed = [this](DevDisplays& d) { changed(d); };
    apply_zone_timer();
}

void DevOverlay::register_commands(
    retroeng::commands::CommandRegistry& registry) {
    DevDisplays::register_commands(registry, displays_);
}

void DevOverlay::changed(const DevDisplays& displays) {
    apply_zone_timer();
    // The text is made again on the next frame.
    has_fps_text_ = false;
    lines_.clear();
    text_made_ = {};
    pointer_made_ = {};
    if (options_.offscreen) {
        return;
    }

    // Kept in the settings file; the rest of the file as it is on disk
    // (this run's command-line overrides stay out of it).
    settings_.show_fps = displays.fps();
    settings_.debug_overlay = displays.debug();
    settings::MenuSettings stored =
        settings::SettingsStore::load(settings_path_);
    stored.show_fps = displays.fps();
    stored.debug_overlay = displays.debug();
    settings::SettingsStore::save(stored, settings_path_);
}

void DevOverlay::use_font(retroeng::render::Renderer& renderer,
                          retroeng::render::BitmapFont* font) {
    view_ = font != nullptr
                ? std::make_unique<OverlayView>(renderer, *font)
                : nullptr;
}

void DevOverlay::apply(const settings::MenuSettings& settings) {
    if (settings.show_fps != applied_show_fps_ &&
        displays_.fps() != settings.show_fps) {
        displays_.set_fps(state_of(settings.show_fps));
    }
    applied_show_fps_ = settings.show_fps;
}

void DevOverlay::keys(retroeng::platform::Input& input) {
    if (input.was_pressed(retroeng::platform::RawKey::F11)) {
        displays_.toggle_fps();
    }
    if (input.was_pressed(retroeng::platform::RawKey::F12)) {
        displays_.toggle_debug();
    }
}

void DevOverlay::apply_zone_timer() {
    if (displays_.debug()) {
        zones_.set(ZoneTiming::On);
        return;
    }

    // Off only after On: the timer nests the zones of the thread that first
    // asks for it, which is the one that switches the overlay on.
    if (zones_.timing() == ZoneTiming::On) {
        zones_.set(ZoneTiming::Off);
    }
}

OverlaySample DevOverlay::sample(const DevScene& scene) {
    OverlaySample s;
    s.frame = present_rate_.summary();
    // This port measures no frame sections and has no GC: the zone timer
    // carries the frame's parts and the memory line stays at zero.
    zones_.copy(zone_list_);
    s.zones = zone_list_;

    const retroeng::render::RenderStats stats = scene.renderer.stats();
    s.memory.gpu_texture_bytes = gpu_texture_bytes_.load();
    s.memory.gpu_mesh_bytes = gpu_mesh_bytes_.load();
    s.renderer.draw_calls = stats.draw_calls;
    s.renderer.triangles = stats.triangles;
    s.renderer.gpu_wait = stats.gpu_wait;
    s.renderer.textures = scene.renderer.texture_count();
    s.renderer.meshes = scene.renderer.mesh_count();
    s.renderer.upload_submits = uploads_per_frame_;
    s.renderer.upload_submits_total = scene.renderer.upload_submits();

    s.system = system_of(scene);
    if (scene.level == nullptr) {
        return s;
    }

    s.extra = devtools::GameLines::lines(
        player_of(scene), devtools::GameSamples::robots(scene.session), objectives_);
    s.extra.push_back(devtools::GameLines::passes(stats));
    return s;
}

int DevOverlay::count_uploads(const retroeng::render::Renderer& renderer) {
    uploads_per_frame_ = renderer.upload_submits() - uploads_at_frame_;
    uploads_at_frame_ = renderer.upload_submits();
    return uploads_per_frame_;
}

void DevOverlay::capture(FrameSnapshot& s, const DevScene& scene, float top) {
    s.overlay_on = view_ != nullptr && (displays_.fps() || displays_.debug());
    s.overlay_debug = displays_.debug();
    s.pointer.reset();
    s.overlay_top = top;
    if (!s.overlay_on) {
        return;
    }

    // The numbers are averages: the text is made again four times a second,
    // the pointer's search once a second.
    constexpr double text_refresh = 0.25;
    constexpr double pointer_refresh = 1.0;
    const std::chrono::steady_clock::time_point now =
        std::chrono::steady_clock::now();
    const bool refresh =
        std::chrono::duration<double>(now - text_made_).count() >=
        text_refresh;
    if (refresh) {
        text_made_ = now;
        fps_text_ = OverlayText::fps_readout(
            present_rate_.summary(), scene.renderer.stats().draw_calls);
        has_fps_text_ = true;
    }

    s.fps_text = has_fps_text_ ? std::optional<std::string>(fps_text_)
                               : std::nullopt;
    if (!displays_.debug()) {
        return;
    }

    if (pointer_ != nullptr &&
        std::chrono::duration<double>(now - pointer_made_).count() >=
            pointer_refresh) {
        pointer_made_ = now;
        objectives_ =
            scene.level != nullptr
                ? pointer_->find(scene.session)
                : devtools::ObjectiveReport::none();
    }

    if (refresh || lines_.empty()) {
        lines_ = OverlayText::lines(sample(scene));
    }

    if (s.level != nullptr && objectives_.target) {
        OverlayTarget target = *objectives_.target;
        target.distance =
            (scene.session.player().position - target.position).length();
        s.pointer = target;
    }

    s.overlay_lines = lines_;
}

void DevOverlay::draw(const FrameSnapshot& s) {
    if (!view_ || !s.overlay_on) {
        return;
    }

    if (s.overlay_debug) {
        view_->draw_lines(s.overlay_lines, s.overlay_top, s.console_pixel);
        if (s.pointer.has_value()) {
            view_->draw_pointer(*s.pointer, s.view_projection,
                                s.console_pixel);
        }
    }

    // The overlay's first line has the same numbers: the readout shows
    // without it.
    if (!s.overlay_debug && s.fps_text.has_value()) {
        view_->draw_fps(*s.fps_text, s.console_pixel);
    }
}

}  // namespace skynet::app
