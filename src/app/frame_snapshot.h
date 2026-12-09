#pragma once

// Port of SkyNet.App/FrameSnapshot.cs: what a frame draws, caught by the
// simulation after its ticks (AppHost::capture_frame) and drawn from on the
// frame-build thread (AppHost::build_frame) while the simulation runs the next
// ticks (docs/plans/engine-threads.md B1). Pooled by the frame build's
// exchange: every list is cleared and refilled, nothing is allocated per frame
// once the lists have grown.
//
//   simulation:  ticks -> capture(S) -> ticks -> ...
//   frame build:            \-> build_frame(S): level, avatars, weapons, HUD,
//                               lights -> present
//
// Interpolation: the camera and the cockpit are caught at the frame's alpha
// between the last two ticks the simulation keeps (PlayerController::view,
// VehicleController::cockpit_world), so the pair travels inside the snapshot.
// A `live` frame also draws the menus, the console, the touch controls and the
// resource churn from live state while the simulation waits for it.
//
// The C# snapshot carries an EnemyRenderer and a RobotFrame; this port's level
// leaves the robots out of its world mesh (Level::load static_robots=false), so
// the frame carries their poses too, drawn by the app's EnemyRenderer.

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "retroeng/core/math.h"
#include "retroeng/core/overlay_text.h"
#include "retroeng/core/phase_ref.h"
#include "retroeng/render/point_light.h"
#include "retroeng/render/render_style.h"
#include "retroeng/render/stereo.h"

#include "world/dropped_sprite.h"
#include "render/actors/enemy_renderer.h"
#include "ui/hud/dos_hud.h"
#include "gameplay/hud/hud_state.h"
#include "render/level.h"
#include "render/actors/avatar_renderer.h"
#include "ui/hud/dm_hud.h"
#include "world/missions/vehicle_mode.h"
#include "render/weapons/view_model.h"
#include "render/weapons/weapon_renderer.h"

#include "app/world_gate.h"

namespace skynet::app {

struct FrameSnapshot {
    /// Menus, the console or the touch controls are on screen: drawn live, the
    /// simulation waits.
    bool live = false;
    /// The phases' counters when the frame was caught (WorldGate::now).
    WorldEpochs epochs;
    std::int64_t animation_ms = 0;
    int width = 0;
    int height = 0;

    // The views.
    retroeng::render::StereoOutput stereo;
    bool stereo_grid = false;
    bool reversed_z = false;
    /// The main view's style: DISPLAY's RENDERER.
    retroeng::render::RenderStyle style = retroeng::render::RenderStyle::Default;
    retroeng::Vec3 eye;
    retroeng::render::FrameViews views;
    retroeng::Vec4 sky;
    std::optional<std::string> shot;
    /// --capture's file for this frame; none: nothing.
    std::optional<std::string> capture_shot;

    /// The automap is up: the frame draws it in place of the map (DOS's
    /// FUN_0013dc00). Its camera comes as numbers, so the frame build needs no
    /// live screen.
    bool automap_open = false;
    float automap_orbit = 0.0f;
    float automap_pitch = 0.0f;
    float automap_distance = 0.0f;
    float automap_heading = 0.0f;
    retroeng::Vec3 automap_target;
    int automap_hovered = -1;

    // The map: null when none is shown (or a full-screen menu hides it).
    retroeng::PhaseRef<Level> level;
    float pixel_angle = 0.0f;
    LevelFrame level_frame;
    /// The robots' poses (drawn by the app's EnemyRenderer).
    actors::RobotFrame robot_frame;
    bool robots = false;
    net::DmFrame bodies;

    // The cockpit.
    bool cockpit = false;
    missions::VehicleMode cockpit_mode =
        missions::VehicleMode::Foot;
    retroeng::Mat4 cockpit_world;

    // The weapons, the drops and the panel (none while riding the torpedo).
    bool riding = false;
    /// --camera-path: the world alone, no gun, panel or hit flash.
    bool cinematic = false;
    weapons::WeaponFrame weapons;
    std::vector<DroppedSprite> drops;
    std::vector<DroppedSprite> dm_items;
    weapons::ViewModelState view_model;
    weapons::ViewModelPose view_model_pose;
    hud::HudState hud;
    /// The HUD's style this frame: the view centre, the gun's foot and the HUD
    /// follow it.
    hud::HudStyle hud_style = hud::HudStyle::Classic;
    /// The screen's pixels per millimetre for the UI's minimum text
    /// (UiMetrics::px_per_mm; 0: none).
    float px_per_mm = 0.0f;
    hud::HudText hud_text;
    /// The campaign's motion detector in hand: its plot and where its art is
    /// drawn (none: not in hand; a deathmatch's is DmHud's).
    std::optional<net::ScannerPlot> scanner;
    std::optional<retroeng::render::RectF> scanner_at;
    bool underwater = false;
    /// The survived hit's flash: its SHADE.003 row (none: no flash) and its
    /// strength (0..1).
    std::optional<int> hit_flash_row;
    float hit_flash_strength = 0.0f;

    // The end banner: the art's name, else the text.
    std::optional<std::string> banner;
    std::optional<std::string> banner_text;

    // The deathmatch's read-outs.
    bool deathmatch = false;
    bool score_board = false;
    hud::DmHudFrame dm_hud;

    // The enhanced look's lights (none: the original look, or no map shown).
    bool lights_on = false;
    std::vector<retroeng::render::PointLight> lights;
    float light_reach = 0.0f;
    int light_budget = 0;

    // The developer overlay.
    bool overlay_on = false;
    bool overlay_debug = false;
    std::vector<std::string> overlay_lines;
    float overlay_top = 0.0f;
    float console_pixel = 0.0f;
    std::optional<std::string> fps_text;
    std::optional<retroeng::devtools::OverlayTarget> pointer;
    retroeng::Mat4 view_projection;
};

}  // namespace skynet::app
