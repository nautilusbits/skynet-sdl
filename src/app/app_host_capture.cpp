// AppHost.Render.cs's CaptureFrame: the simulation's half of a frame, a copy
// of everything the frame draws.

#include "app/app_host.h"

#include <algorithm>
#include <cstddef>
#include <utility>
#include <vector>

#include "retroeng/audio/audio_capture.h"
#include "retroeng/core/dev_console.h"
#include "retroeng/core/frame_capture.h"
#include "retroeng/core/prof.h"
#include "retroeng/platform/input.h"
#include "retroeng/render/console_view.h"
#include "retroeng/render/view.h"

#include "app/app_zones.h"
#include "app/game_context.h"
#include "gameplay/campaign/game_session.h"
#include "gameplay/campaign/hit_flash.h"
#include "gameplay/hud/ui_metrics.h"
#include "gameplay/player/player_controller.h"
#include "gameplay/vehicles/vehicle_controller.h"
#include "gameplay/vehicles/vehicle_rig.h"
#include "gameplay/weapons/inventory.h"
#include "gameplay/weapons/weapon_system.h"
#include "net/dm_game.h"
#include "render/actors/enemy_renderer.h"
#include "render/enhanced/enhanced_effects.h"
#include "ui/hud/dm_hud.h"
#include "ui/hud/dos_hud.h"
#include "ui/menu/menu_system.h"
#include "world/missions/torpedo_ride.h"

namespace skynet::app {

namespace {

using campaign::GameSession;
using campaign::SessionPhase;
using hud::HudFormat;
using hud::HudState;
using missions::TorpedoRide;
using retroeng::Vec3;
using retroeng::render::FrameViews;
using retroeng::render::View;
using weapons::Inventory;
using weapons::ViewModelState;

/// The soonest planted satchel's seconds left, -1 for none: DOS's countdown
/// (act 0x1A; AppHost.Render.cs FuseLeft).
float fuse_left(const weapons::WeaponSystem& weapons) {
    float left = -1.0f;
    for (const weapons::Projectile& p : weapons.projectiles()) {
        if (!p.fuse || (left >= 0.0f && left <= *p.fuse)) {
            continue;
        }
        left = std::max(*p.fuse, 0.0f);
    }
    return left;
}

/// The view-model's state for a frame (AppHost.Render.cs): the gun in hand, a
/// rocket's eye, and hidden under a menu or when the soldier is down.
ViewModelState view_model_state(GameSession& session) {
    ViewModelState state;
    state.record = session.weapons().inventory().primary();
    state.rocket_eye = session.weapons().rocket_eye().has_value();
    state.hidden =
        !session.soldier().alive() || session.phase() != SessionPhase::Playing;
    return state;
}

/// The bytes a caught frame holds: its own and its lists' (the strings'
/// buffers aside).
std::size_t snapshot_bytes(const FrameSnapshot& s) {
    const auto bytes = [](const auto& list) {
        return list.size() * sizeof(list[0]);
    };
    return sizeof(s) + bytes(s.robot_frame.shots) +
           bytes(s.robot_frame.wrecks) + bytes(s.robot_frame.nav_paths) +
           bytes(s.weapons.effects) + bytes(s.weapons.projectiles) +
           bytes(s.weapons.pieces) + bytes(s.weapons.puffs) +
           bytes(s.weapons.blasts) + bytes(s.drops) + bytes(s.dm_items) +
           bytes(s.lights) + bytes(s.overlay_lines);
}

/// DOS 0x126016's LOCK under an aimed gun's crosshair while a steered rocket
/// has a pick.
bool shows_lock(GameSession& game) {
    const std::vector<weapons::WeaponRecord>& records =
        game.weapons().table().weapons;
    const int primary = game.weapons().inventory().primary();
    const bool aimed =
        primary >= 0 &&
        primary < static_cast<int>(records.size()) &&
        records[static_cast<std::size_t>(primary)].aimed();
    return game.weapons().lock() != nullptr && aimed;
}

/// The DOS panel, crosshair and lines. `dm` null: the campaign's.
HudState panel_state(GameSession& game, net::DmGame* dm, int north_degrees,
                     const settings::MenuSettings& settings) {
    const Inventory& inventory = game.weapons().inventory();
    const campaign::Soldier& soldier = game.soldier();
    HudState state = HudState::empty();
    state.health = soldier.health;
    state.max_health =
        dm != nullptr ? dm->max_health() : campaign::Soldier::max_health;
    state.armour = soldier.armour;
    state.primary_record = inventory.primary();
    state.primary_ammo =
        inventory.ammo_for(inventory.primary());
    state.secondary_record = inventory.thrown();
    state.secondary_ammo =
        inventory.ammo_for(inventory.thrown());
    // The player's yaw turns counter-clockwise; the compass wants
    // a clockwise bearing.
    state.bearing =
        HudFormat::bearing(-game.player().yaw, north_degrees);
    state.crosshair_hidden =
        game.weapons().rocket_eye().has_value() ||
        game.phase() != SessionPhase::Playing ||
        (dm != nullptr && !soldier.alive());
    state.crosshair = settings.crosshair;
    // RADCOUNT's dose, the soonest satchel's countdown and DOS
    // 0x126016's LOCK under an aimed gun's crosshair while a
    // steered rocket has a pick.
    state.radiation = static_cast<float>(game.radiation_dose());
    state.countdown = fuse_left(game.weapons());
    if (shows_lock(game)) {
        state.lock = game.text("TargetLock", "LOCK");
    }
    return state;
}

}  // namespace

void AppHost::capture_frame(FrameSnapshot& s, float alpha) {
    GameSession& game = session();

    // Frozen: the loop's alpha still sweeps 0..1, so the view would shake
    // between the last two ticks; the frame is drawn where the game stands.
    if (frozen()) {
        alpha = 1.0f;
    }

    const retroeng::platform::Resolution target = renderer_->target();
    const int width = target.width > 0 ? target.width : window_.width();
    const int height = target.height > 0 ? target.height : window_.height();

    // The title has no map yet: the session enters one when a game starts.
    if (game.map_file() != nullptr &&
        (!level_ || game.maps_entered() != level_entry_)) {
        enter_level();
    }

    s.animation_ms = animation_ms();
    s.live = live_ui();
    s.width = width;
    s.height = height;
    s.hud_style = settings_.hud_style;

    // The camera; the title draws the menus over black. A full-screen menu
    // (the title, the mission screen) hides the game; the Esc menu darkens it
    // (AppHost.Render's `covered`).
    FrameCamera camera;
    camera.views = FrameViews::mono(View());
    camera.covered = menu_ != nullptr && menu_->is_open() &&
                     menu_->current() != nullptr &&
                     !menu_->current()->over_game();

    // 3D VIEW: the canvas's eye layout, the head tracking and the viewer's
    // touch, before anything is drawn.
    s.stereo = stereo_.output();
    stereo_.apply_frame(s.stereo);
    s.stereo_grid = options_.stereo_grid;
    // The enhanced look's scene has reversed, infinite depth (the original
    // keeps its own).
    s.reversed_z = lit_shadows_.has_value();
    s.style = settings_.style;

    if (level_) {
        // --camera-path flies by the animation clock (a capture's step).
        std::optional<CameraPose> path;
        if (camera_path_) {
            path = camera_path_->at(
                static_cast<float>(animation_ms() - camera_path_start_ms_) /
                1000.0f);
        }
        s.cinematic = path.has_value() || options_.no_hud;
        catch_camera(camera, s, alpha,
                     CameraScene{game, context_->vehicles(), dm(), window_,
                                 *renderer_, stereo_, *level_,
                                 pending_look(), path});
        if (!camera.covered) {
            capture_world(s, alpha, camera);
        }
    }
    s.eye = camera.eye;
    s.views = camera.views;
    s.sky = camera.sky;
    s.view_projection = camera.view_projection;
    s.level = level_ != nullptr && !camera.covered
                  ? retroeng::PhaseRef<Level>(
                        level_.get(), &world_gate_.clock(WorldChange::Map))
                  : nullptr;
    if (s.level != nullptr && dm() == nullptr) {
        // DOS FUN_00136fb1: what the soldier's view holds is seen.
        automap_.mark_seen(*level_, *data_, game, s.view_projection,
                           camera.eye);
    }

    // The automap draws in place of the map (AppHost.Render.cs's s.Automap).
    automap_.capture(s);

    capture_lights(s, camera);

    // The developer displays, under the console (lowered as it slides away).
    dev_overlay_.capture(
        s,
        DevScene{*renderer_, window_, game, level_.get(),
                 context_->vehicles(), far_override_},
        console_view_ && console_ ? console_view_->bottom(*console_) : 0.0f);
    s.px_per_mm = hud::UiMetrics::px_per_mm(
        renderer_->target().width, window_.width_mm(), settings_.ui_scale);
    s.console_pixel = hud::UiMetrics::console_pixel(
        height, console_line_height_, s.px_per_mm);
    ++frames_;

    capture_shots(s);
    plot_frame(s);

    // Last: a change during the capture (a level entered) is the frame's.
    s.epochs = world_gate_.now();
}

std::int64_t AppHost::animation_ms() const {
    // A capture's fixed step, the frozen DOS clock, else the machine's
    // milliseconds.
    if (options_.freeze) {
        return static_cast<std::int64_t>(Options::frozen_clock_ms);
    }
    if (capture_) {
        return static_cast<std::int64_t>(capture_->milliseconds());
    }
    return std::chrono::duration_cast<std::chrono::milliseconds>(
               std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

void AppHost::capture_world(FrameSnapshot& s, float alpha,
                            const FrameCamera& camera) {
    capture_level(s, alpha);
    capture_cockpit(s, alpha, camera);

    // The ride's view has neither the weapon nor the panel.
    s.riding = camera.riding;
    s.scanner.reset();
    s.scanner_at.reset();
    if (!camera.riding) {
        capture_weapons(s, alpha);
        capture_gun(s);
        capture_panel(s);
    }

    capture_overlays(s);
    capture_net_hud(s, camera);
}

void AppHost::capture_level(FrameSnapshot& s, float alpha) {
    GameSession& game = session();
    const TorpedoRide* torpedo = game.torpedo();
    // The level's frame copies the live behaviour, the pickups taken
    // and the water; the Level itself is not written.
    hidden_sprites_.clear();
    for (const int offset : game.taken_pickups()) {
        hidden_sprites_.insert(offset);
    }
    LevelInputs in;
    in.poses = game.behaviour();
    in.hidden_sprites = &hidden_sprites_;
    in.drops = &game.drops();
    in.water_surface =
        game.water() != nullptr
            ? std::optional<float>(game.water()->surface())
            : std::nullopt;
    in.water_pass = !(torpedo != nullptr && torpedo->riding());
    // The animated records by the capture's clock too (and under
    // --freeze); live, they keep the machine's.
    in.clock_ms = (capture_ || options_.freeze)
                      ? std::optional<std::int64_t>(s.animation_ms)
                      : std::nullopt;
    // The movers glide between the last two ticks (Interpolation).
    level_->capture(in, s.level_frame, alpha);
    s.pixel_angle =
        hud::UiMetrics::fov_y(FrameCamera::field_of_view(),
                              renderer_->aspect_ratio()) /
        static_cast<float>(std::max(s.height, 1));

    // The live robots' poses, drawn through the animated models (the
    // level left their static frame-0 poses out).
    s.robots = false;
    if (robot_renderer_ && game.robots() != nullptr) {
        // The robots glide between the last two ticks (Interpolation).
        robot_renderer_->capture(*game.robots(), s.robot_frame, alpha);
        s.robots = true;
    }

    // The deathmatch's other players and parked vehicles.
    if (dm() != nullptr) {
        dm()->capture(s.bodies);
    } else {
        s.bodies.clear();
    }
}

void AppHost::capture_cockpit(FrameSnapshot& s, float alpha,
                              const FrameCamera& camera) {
    GameSession& game = session();
    // The vehicle seen from inside, unless noclip, a rocket's eye or
    // the torpedo ride takes the view.
    const vehicles::VehicleRig& rig = context_->vehicles();
    s.cockpit = rig.riding() && !game.player().noclip &&
                !game.weapons().rocket_eye().has_value() && !camera.riding;
    if (s.cockpit) {
        s.cockpit_mode = rig.controller().mode();
        s.cockpit_world =
            rig.controller().cockpit_world(alpha, pending_look());
    }
}

void AppHost::capture_weapons(FrameSnapshot& s, float alpha) {
    GameSession& game = session();
    // The shots and the pieces glide between the last two ticks.
    weapons::WeaponRenderer::capture(game.weapons(), s.weapons, alpha);
    s.drops.assign(game.drops().begin(), game.drops().end());
    s.dm_items.clear();
    if (dm() != nullptr) {
        // The arena's items, from the server's list.
        s.dm_items = dm()->items();
    }
}

void AppHost::capture_gun(FrameSnapshot& s) {
    // The view model ticks with the frame's own seconds (held
    // while the game is): a capture's fixed step, not the wall
    // clock (a saved frame takes far longer than a step).
    const float frame_seconds =
        (menu_ != nullptr && menu_->pauses_game()) ||
                (console_ != nullptr && console_->is_open()) ||
                options_.freeze
            ? 0.0f
            : static_cast<float>(capture_ ? capture_->step()
                                          : frame_times_.last());
    s.view_model = view_model_state(session());
    s.view_model.on_foot = !context_->vehicles().riding();
    if (dm() != nullptr && !dm()->own_view()) {
        s.view_model.hidden = true;
    }
    view_model().tick(frame_seconds, s.view_model);
    s.view_model_pose = view_model().pose();
}

void AppHost::capture_panel(FrameSnapshot& s) {
    GameSession& game = session();
    // In a vehicle the panel shows the cockpit: its gun's energy, the rockets
    // and the hull on the armour bar (AppHost.Render.cs's vehicles.Hud).
    s.hud = context_->vehicles().hud(
        panel_state(game, dm(), north_degrees_, settings_));
    hud().capture(s.hud_text);

    // The campaign's motion detector plots on its own art (FUN_0011ff00).
    if (dm() == nullptr && game.detector_active()) {
        s.scanner = game.scanner();
        s.scanner_at = view_model().placed(s.view_model, s.view_model_pose,
                                           s.width, s.height, s.hud_style);
    }
}

void AppHost::capture_overlays(FrameSnapshot& s) {
    GameSession& game = session();
    // DOS swaps the whole VGA palette to SKYNTWTR.COL while the head
    // is under.
    s.underwater = game.breath().is_under();

    // DOS's red flash of a hit lived through; a deathmatch has its
    // own (DmHud), death its own.
    const campaign::HitFlash& flash = game.hit_flash();
    s.hit_flash_row = dm() == nullptr && game.soldier().alive()
                          ? flash.row()
                          : std::nullopt;
    s.hit_flash_strength =
        s.hit_flash_row.has_value() ? flash.strength() : 0.0f;

    // DOS's end banner over the frozen frame; the text only when the
    // data lacks the art, and after the campaign.
    const char* banner = game.banner_image();
    s.banner = banner != nullptr
                   ? std::optional<std::string>(banner)
                   : std::nullopt;
    const char* banner_text =
        banner != nullptr
            ? (game.phase() == SessionPhase::Failed ? "MISSION FAILED"
                                                    : "WELL DONE")
            : (game.phase() == SessionPhase::CampaignOver
                   ? "THE END"
                   : nullptr);
    s.banner_text = banner_text != nullptr
                        ? std::optional<std::string>(banner_text)
                        : std::nullopt;
}

void AppHost::capture_net_hud(FrameSnapshot& s, const FrameCamera& camera) {
    net::DmGame* game = dm();
    // The deathmatch's read-outs (the board while TAB is held).
    s.deathmatch = game != nullptr;
    if (game == nullptr) {
        return;
    }

    s.score_board = game->show_scores ||
                    input_->is_held(retroeng::platform::RawKey::Tab);
    // The gun in hand, where the scanner's plot goes.
    const std::optional<retroeng::render::RectF> gun =
        camera.riding
            ? std::nullopt
            : view_model().placed(s.view_model, s.view_model_pose, s.width,
                                  s.height, s.hud_style);
    hud::DmHud::capture(*game, s.dm_hud, s.width, s.height,
                        camera.view_projection, camera.eye, gun, s.hud_style);
}

void AppHost::capture_lights(FrameSnapshot& s, const FrameCamera& camera) {
    const bool lighting = lit_shadows_.has_value();
    s.lights.clear();
    s.lights_on = lighting && level_ != nullptr && !camera.covered;
    if (!s.lights_on) {
        return;
    }

    // The lights flicker and burn by the animation clock (AppHost.cs's
    // AnimationMs).
    // G6: the weapons shadow at SHADOWS High in a campaign (GitHub #5, #17);
    // the lamps nearest the eye take the slots left (LampShadows).
    const auto zone = retroeng::Prof::zone(AppZones::gather_lights);
    effects_->collect(s.lights, *level_, *data_,
                      static_cast<float>(s.animation_ms) / 1000.0f, camera.eye,
                      *lit_shadows_,
                      dm() != nullptr ? enhanced::PlayKind::Network
                                      : enhanced::PlayKind::Campaign,
                      session().behaviour(), &session().weapons(), true);
    s.light_reach = level_->far();
    s.light_budget = level_->light_budget;
}

void AppHost::capture_shots(FrameSnapshot& s) {
    // The exit's present time is the later half's, as the frame time
    // (AppHost.Render.cs).
    if (max_frames_ > 0 && frames_ == max_frames_ / 2) {
        renderer_->reset_present_time();
        half_presented_ = presented_.load();
        half_time_ = std::chrono::steady_clock::now();
    }

    // The last frame (--screenshot) and --menu-script's shot of this frame.
    const std::optional<std::string> pending = std::move(pending_shot_);
    pending_shot_.reset();
    if (options_.screenshot && max_frames_ > 0 && frames_ == max_frames_) {
        s.shot = options_.screenshot;
    } else {
        s.shot = pending;
    }
    s.capture_shot.reset();
    if (capture_) {
        s.capture_shot = capture_->take();
    }
    if (sound_capture_) {
        sound_capture_->step();
    }
}

void AppHost::plot_frame(const FrameSnapshot& s) {
    // The profiler's frame ends with the drawn one (the zone timer's averages
    // roll here; the engine's loop leaves it to the host).
    retroeng::Prof::frame();

    const int uploads = dev_overlay_.count_uploads(*renderer_);
    const retroeng::render::RenderStats stats = renderer_->stats();
    retroeng::Prof::plot("Draw calls", static_cast<double>(stats.draw_calls));
    retroeng::Prof::plot("Triangles", static_cast<double>(stats.triangles));
    retroeng::Prof::plot("Upload submits", static_cast<double>(uploads));
    retroeng::Prof::plot("Snapshot bytes",
                         static_cast<double>(snapshot_bytes(s)));
}

retroeng::Vec2 AppHost::pending_look() const {
    // The mouse motion the next tick turns by, drawn now (#51; demos and the
    // network see no change); none while it would not reach the soldier.
    if (frozen() || demos_.playing() || (menu_ != nullptr && menu_->is_open()) ||
        (console_ && console_->is_open()) || !session().steering()) {
        return {};
    }
    if (dm() != nullptr && (dm()->input_blocked() || dm()->replay() != nullptr)) {
        return {};
    }
    return {input_->mouse_x(), input_->mouse_y()};
}

}  // namespace skynet::app
