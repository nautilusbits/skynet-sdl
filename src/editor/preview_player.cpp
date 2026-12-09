#include "editor/preview_player.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <exception>
#include <utility>
#include <vector>

#include <imgui.h>

#include "retroeng/core/frame_capture.h"
#include "retroeng/core/log.h"
#include "retroeng/core/math.h"
#include "retroeng/core/world_definition.h"
#include "retroeng/platform/window.h"
#include "retroeng/render/lighting.h"
#include "retroeng/render/material.h"
#include "retroeng/render/point_light.h"
#include "retroeng/render/projection.h"
#include "retroeng/render/renderer.h"
#include "retroeng/render/shading.h"
#include "retroeng/render/view.h"
#include "assets/missions/mission_file.h"
#include "assets/texture_store.h"
#include "core/look.h"
#include "core/options.h"
#include "settings/menu_settings.h"
#include "editor/capture_clock.h"
#include "editor/editor_camera.h"
#include "editor/editor_options.h"
#include "editor/editor_prefs.h"
#include "editor/editor_session.h"
#include "editor/editor_window.h"
#include "editor/editor_world.h"
#include "editor/inspect_model.h"
#include "editor/inspect_window.h"
#include "editor/level_terrain.h"
#include "editor/mission_opener.h"
#include "editor/preview_console.h"
#include "editor/preview_session.h"
#include "editor/preview_settings.h"
#include "editor/shown_level.h"
#include "editor/transform_tool.h"
#include "editor/view_choices.h"
#include "editor/window_reveal.h"
#include "formats/map_file.h"
#include "gameplay/campaign/campaign_controls.h"
#include "gameplay/campaign/game_session.h"
#include "gameplay/campaign/mission_end.h"
#include "gameplay/campaign/soldier.h"
#include "gameplay/enemies/robots.h"
#include "gameplay/player/player_controller.h"
#include "render/actors/enemy_renderer.h"
#include "render/enhanced/enhanced_effects.h"
#include "render/enhanced/look_lighting.h"
#include "render/level.h"
#include "render/weapons/weapon_renderer.h"
#include "world/baking/block_store.h"
#include "world/baking/map_block.h"
#include "world/dropped_sprite.h"
#include "world/water/water_level.h"

namespace skynet::editor {

namespace {

using retroeng::Vec3;
using retroeng::Vec4;

constexpr float degrees_per_radian = 180.0f / 3.14159265358979323846f;
/// The preview line's distance from the view's corner (pixels).
constexpr float overlay_margin = 8.0f;
/// How long a preview plays before Fire trigger sets its record off
/// (seconds): the level is seen as it was first.
constexpr float fire_delay = 1.0f;
/// How long F6's hint stays on the preview line (seconds).
constexpr double fire_hint_seconds = 4.0;

/// "MAP.210": the map's name in the log and the overlay.
std::string map_name(int map) {
    char text[24] = {};
    std::snprintf(text, sizeof(text), "MAP.%03d", map);
    return text;
}

/// SessionPhase's name (the C# enum's ToString).
const char* phase_name(campaign::SessionPhase phase) {
    switch (phase) {
        case campaign::SessionPhase::Playing:
            return "Playing";
        case campaign::SessionPhase::Complete:
            return "Complete";
        case campaign::SessionPhase::Failed:
            return "Failed";
        case campaign::SessionPhase::CampaignOver:
            return "CampaignOver";
    }
    return "Playing";
}

}  // namespace

PreviewPlayer::PreviewPlayer(const EditorOptions& options,
                             EditorSession& session, ShownLevel& shown,
                             EditorCamera& camera, ViewChoices& view,
                             const EditorPrefs& prefs, EditorWindow& window,
                             WindowReveal& reveal, CaptureClock& capture,
                             MissionOpener& opener, LevelTerrain& terrain,
                             TransformTool& transform, InspectModel& inspect,
                             InspectWindow& inspect_window)
    : options_(options),
      session_(session),
      shown_(shown),
      camera_(camera),
      view_(view),
      prefs_(prefs),
      window_(window),
      reveal_(reveal),
      capture_(capture),
      opener_(opener),
      terrain_(terrain),
      transform_(transform),
      inspect_(inspect),
      inspect_window_(inspect_window) {}

PreviewPlayer::~PreviewPlayer() = default;

bool PreviewPlayer::start(bool from_camera, std::optional<PreviewFire> fire) {
    // From the Play menu or F5: the level goes once this frame has drawn.
    if (opener_.later([this, from_camera, fire] { start(from_camera, fire); })) {
        return true;
    }
    if (preview_ || session_.doc() == nullptr ||
        session_.doc()->mission() == nullptr || !shown_.instance() ||
        session_.world() == nullptr || window_.renderer() == nullptr) {
        return false;
    }

    // An arena plays the game's own mission table; a mission the document's.
    preview_mission_ =
        session_.arena_open()
            ? std::nullopt
            : missions::MissionTable::for_game(session_.data()->game())
                  .by_number(session_.world()->mission().number());

    const missions::MissionFile& mission = *session_.doc()->mission();
    const int arrival = *shown_.instance() == mission.world().start().instance
                            ? mission.world().start().arrival
                            : 0;
    std::optional<Vec3> feet;
    if (from_camera) {
        feet = camera_.eye -
               Vec3{0.0f, player::PlayerController::eye_height, 0.0f};
    }

    try {
        preview_ = std::make_unique<PreviewSession>(
            *session_.data(), *session_.doc(),
            preview_mission_ ? &*preview_mission_ : nullptr, *shown_.instance(),
            arrival,
            [this](const retroeng::WorldInstance& instance) {
                return block(instance);
            },
            feet, camera_.yaw,
            [this](int map) { return terrain_.edited_wld(map); });
    } catch (const std::exception& e) {
        retroeng::Log::error(
            "Preview",
            *shown_.instance() + ": does not start (" + e.what() + ")");
        preview_mission_.reset();
        return false;
    }

    return_to_ = shown_.instance();
    play_input_ = std::make_unique<retroeng::platform::Input>(
        &preview_->controls().actions);
    // His game keys and mouse, read only.
    preview_settings::apply(
        preview_settings::load(preview_settings::path(options_)),
        *play_input_);
    if (!console_) {
        console_ = std::make_unique<PreviewConsole>(
            [this]() -> campaign::GameSession& { return preview_->session(); });
        inspect_.register_commands(console_->registry());
    }
    console_->attach(*window_.renderer(), preview_->data());
    preview_shown_.reset();
    preview_clock_ = 0.0f;
    fire_ = std::move(fire);
    fire_at_ = preview_->session().clock() + fire_delay;
    fire_entry_ = LevelEntry{preview_->session().map_number(),
                             preview_->session().maps_entered()};
    inspect_.start();
    transform_.cancel();
    shown_.unload_for_preview();
    shown_.mark();
    retroeng::Log::info("Preview", *shown_.instance() + ": playing" +
                                       (from_camera ? " from the camera" : "") +
                                       " (Esc returns to editing)");
    return true;
}

void PreviewPlayer::stop() {
    if (!preview_) {
        return;
    }

    // The renderers go before the textures and the level they read, and the
    // session last (its data is what the level was loaded from).
    preview_weapons_.reset();
    preview_robots_.reset();
    preview_textures_.reset();
    preview_level_.reset();
    play_input_.reset();
    preview_shown_.reset();
    preview_.reset();
    preview_mission_.reset();
    fire_.reset();
    shown_.effects().forget();
    console_->shut(window_.window());
    window_.window()->capture_mouse(retroeng::platform::Capture::Off);
    retroeng::Log::info("Preview", "Back to editing");
    if (return_to_) {
        opener_.show(*return_to_, 0, true);
    }
}

bool PreviewPlayer::frame(float dt,
                          const std::optional<std::string>& screenshot) {
    if (!preview_ || !play_input_) {
        return true;
    }

    // The console first: open (or opened or shut by this frame's key) it has
    // the keys and the mouse, the game gets none (no look, no Esc).
    const bool console = console_->frame(*play_input_, window_.window(), dt);
    if (!console && play_input_->was_pressed(preview_->controls().pause)) {
        stop();
        return false;
    }

    // The Inspect window clicked (F8): the game gets no keys or mouse, as
    // with the console.
    if (!console && inspect_.interactive()) {
        play_input_->withhold();
    }

    // Looking takes the mouse; the console and the Inspect window free it.
    if (!options_.offscreen) {
        window_.window()->capture_mouse(
            console_->open() || inspect_.interactive()
                ? retroeng::platform::Capture::Off
                : retroeng::platform::Capture::On);
    }

    // Inspect holding the cursor pauses the game; the time is not caught up
    // after.
    if (!inspect_.pauses()) {
        preview_clock_ += dt;
    }
    while (preview_clock_ >= campaign::GameSession::dt) {
        preview_clock_ -= campaign::GameSession::dt;
        preview_->tick(play_input_->latch());
        fire_due();
    }

    campaign::GameSession& session = preview_->session();
    const retroeng::WorldInstance* instance = session.instance();
    if (instance != nullptr &&
        (!preview_shown_ ||
         *preview_shown_ !=
             std::make_pair(instance->id, session.map_number()))) {
        build_level();
    }

    inspect_.collect(session);
    draw(preview_clock_ / campaign::GameSession::dt, screenshot);
    return true;
}

void PreviewPlayer::overlay() {
    // The Inspect window stays clickable while the console has the cursor.
    inspect_window_.keys();
    inspect_window_.draw(console_->open() ? InspectMode::Console
                                          : InspectMode::Preview);

    // The console slides over the overlay's place.
    if (console_->open()) {
        return;
    }

    // F6 fires the editor's selection, which the preview does not have: it
    // says how to get there instead of doing nothing.
    if (ImGui::IsKeyPressed(ImGuiKey_F6, false)) {
        fire_hint_until_ = ImGui::GetTime() + fire_hint_seconds;
        retroeng::Log::info("Fire", "Fire trigger needs the editor: Esc "
                                    "leaves Preview, then F6");
    }

    // The Inspect lines under this one.
    const float top = 2.0f * overlay_margin + ImGui::GetTextLineHeight() +
                      2.0f * ImGui::GetStyle().WindowPadding.y;
    inspect_window_.draw_overlay(view_projection_, top);

    const campaign::GameSession& session = preview_->session();
    const ImGuiViewport* main = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(ImVec2(main->Pos.x + 8.0f, main->Pos.y + 8.0f));
    ImGui::SetNextWindowViewport(main->ID);
    ImGui::SetNextWindowBgAlpha(0.6f);
    constexpr ImGuiWindowFlags flags =
        ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize |
        ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoSavedSettings |
        ImGuiWindowFlags_NoDocking;
    if (ImGui::Begin("##preview", nullptr, flags)) {
        const retroeng::WorldInstance* instance = session.instance();
        const bool fire_hint = ImGui::GetTime() < fire_hint_until_;
        char line[512] = {};
        std::snprintf(
            line, sizeof(line),
            "PREVIEW  %s %s  health %.0f  %s  -  ` console, F8 frees the "
            "cursor for Inspect, Esc returns to editing%s",
            instance != nullptr ? instance->id.c_str() : "",
            map_name(session.map_number()).c_str(), session.soldier().health,
            phase_name(session.phase()),
            fire_hint ? "  -  F6 fires from the editor: Esc first" : "");
        ImGui::TextUnformatted(line);
    }
    ImGui::End();
}

void PreviewPlayer::fire_due() {
    if (!fire_ || preview_->session().clock() < fire_at_) {
        return;
    }

    const PreviewFire fire = *fire_;
    fire_.reset();
    const campaign::GameSession& session = preview_->session();
    const retroeng::WorldInstance* instance = session.instance();
    const LevelEntry entry{session.map_number(), session.maps_entered()};
    if (instance == nullptr || instance->id != fire.instance ||
        entry != fire_entry_) {
        retroeng::Log::warn("Fire", "The preview left or restarted " +
                                        fire.instance + ": nothing set off");
        return;
    }
    if (!preview_->fire(fire.key)) {
        retroeng::Log::warn("Fire", "The preview cannot set the record off now");
        return;
    }
    retroeng::Log::info("Fire", "Set off in the preview");
}

std::shared_ptr<const baking::MapBlock> PreviewPlayer::block(
    const retroeng::WorldInstance& instance) {
    if (session_.shown_edits(instance) == nullptr &&
        !terrain_.edited_wld(EditorWorld::map_of(instance)) &&
        session_.blocks()) {
        return session_.blocks()->load(
            missions::MissionFile::block_map(instance));
    }
    return nullptr;
}

void PreviewPlayer::build_level() {
    campaign::GameSession& session = preview_->session();
    const retroeng::WorldInstance* instance = session.instance();
    if (instance == nullptr) {
        return;
    }

    shown_.release_resources();
    shown_.clear_tables();
    shown_.mark();

    const formats::MapFile* edits = session_.shown_edits(*instance);
    std::shared_ptr<const baking::MapBlock> block;
    if (edits == nullptr && session_.blocks()) {
        block = session_.blocks()->load(session.route().block_map());
    }
    preview_level_ =
        Level::load(*window_.renderer(), preview_->data(), session.map_number(),
                    false, block.get(), edits);
    preview_textures_ =
        std::make_unique<TextureStore>(window_.renderer(), preview_->data());
    preview_robots_ = std::make_unique<actors::EnemyRenderer>(
        *window_.renderer(), *preview_textures_, preview_level_->palette(),
        preview_level_.get());
    preview_level_->detail = view_.settings.detail;
    preview_level_->far_override =
        prefs_.draw_distance > 0.0f ? std::optional<float>(prefs_.draw_distance)
                                    : std::nullopt;
    preview_hidden_.clear();
    for (const int offset : session.taken_pickups()) {
        preview_hidden_.insert(offset);
    }

    if (view_.settings.look == Look::Enhanced) {
        window_.renderer()->set_lighting(
            enhanced::LookLighting::for_level(*preview_level_, view_.settings));
    } else {
        window_.renderer()->set_lighting(std::nullopt);
    }
    const bool lit = window_.renderer()->lighting().has_value();
    window_.renderer()->set_gamma(
        lit ? retroeng::render::Renderer::default_gamma
            : view_.settings.gamma());
    window_.renderer()->set_anti_aliasing(
        lit ? view_.settings.anti_aliasing
            : retroeng::render::AntiAliasing::Off);

    // The shots, blasts and drops as the game draws them.
    preview_weapons_ = std::make_unique<weapons::WeaponRenderer>(
        *window_.renderer(), preview_->data(), preview_level_->palette());
    session.weapons().effect_frames = [this](int bank) {
        return preview_weapons_ ? preview_weapons_->frames_of(bank) : 0;
    };
    enhanced::EnhancedEffects::apply(
        *preview_level_, view_.settings.light_budget, view_.settings.particles,
        preview_weapons_.get());
    preview_weapons_->apply(window_.renderer()->lighting());
    preview_level_->apply(view_.settings.look);

    std::vector<retroeng::render::Material> materials =
        preview_level_->materials();
    const std::vector<retroeng::render::Material> weapon_materials =
        preview_weapons_->preload(session.weapons().table());
    materials.insert(materials.end(), weapon_materials.begin(),
                     weapon_materials.end());
    if (window_.renderer()->lighting()) {
        for (const retroeng::render::Material& material : materials) {
            window_.renderer()->prepare(material);
        }
    }
    window_.renderer()->warm_up(materials);
    window_.renderer()->flush_uploads();

    preview_shown_ = std::make_pair(instance->id, session.map_number());
    retroeng::Log::info("Preview", instance->id + ": " +
                                       map_name(session.map_number()) +
                                       (edits != nullptr ? " as edited" : ""));
}

void PreviewPlayer::draw(float alpha,
                         const std::optional<std::string>& screenshot) {
    campaign::GameSession& session = preview_->session();
    const player::PlayerView player = session.player().view(alpha);
    const Vec3 eye = player.eye;
    const retroeng::Mat4 view = player.view;
    const bool lit = window_.renderer()->lighting().has_value();
    window_.renderer()->set_reversed_z(lit);
    const float aspect = window_.renderer()->aspect_ratio();
    const retroeng::Mat4 projection =
        lit ? retroeng::render::projection::reversed_infinite(
                  camera_.field_of_view(), aspect, EditorCamera::near_plane)
            : retroeng::Mat4::create_perspective_field_of_view(
                  camera_.field_of_view(), aspect, EditorCamera::near_plane,
                  EditorCamera::far_plane);
    retroeng::Mat4 rotation = view;
    rotation.m[12] = 0.0f;
    rotation.m[13] = 0.0f;
    rotation.m[14] = 0.0f;
    retroeng::Mat4 clip_to_direction;
    (rotation * projection).try_invert(clip_to_direction);

    Vec4 sky{0.0f, 0.0f, 0.0f, 1.0f};
    window_.renderer()->set_lights(nullptr, 0);
    if (preview_level_) {
        // FollowDrawDistance: a changed view distance into the far clip, the
        // depth cue and the enhanced haze.
        const std::optional<float> wanted =
            prefs_.draw_distance > 0.0f
                ? std::optional<float>(prefs_.draw_distance)
                : std::nullopt;
        if (preview_level_->far_override != wanted) {
            preview_level_->far_override = wanted;
            if (window_.renderer()->lighting()) {
                retroeng::render::Lighting lighting =
                    enhanced::LookLighting::for_level(
                        *preview_level_, preview_level_->dusk_sun_direction(),
                        view_.settings.gamma(), view_.settings.shadows,
                        view_.settings.ambient_scale(),
                        view_.settings.ambient_occlusion, view_.settings.glow);
                const std::pair<float, float> relief =
                    enhanced::LookLighting::relief_of(view_.settings.relief);
                lighting.surface_relief =
                    view_.settings.relief != ReliefLevel::Off;
                lighting.relief_strength = relief.first;
                lighting.relief_fill = relief.second;
                window_.renderer()->set_lighting(lighting);
            }
            preview_level_->apply(view_.settings.look);
        }

        sky = preview_level_->sky_colour();
        const water::WaterLevel* water = session.water();
        LevelInputs in;
        in.poses = session.behaviour();
        in.hidden_sprites = &preview_hidden_;
        in.water_surface = water != nullptr
                               ? std::optional<float>(water->surface())
                               : std::nullopt;
        const std::vector<DroppedSprite>& drops = session.drops();
        in.drops = &drops;
        in.clock_ms = capture_.ms();
        preview_level_->draw(
            in, eye,
            camera_.field_of_view() /
                std::max(
                    static_cast<float>(window_.renderer()->target().height),
                    1.0f));
        const std::int64_t now =
            static_cast<std::int64_t>(session.clock() * 1000.0f);
        if (session.robots() != nullptr && preview_robots_) {
            preview_robots_->draw(*session.robots(), now);
        }
        if (preview_weapons_) {
            preview_weapons_->draw(session.weapons(), eye);
            preview_weapons_->draw_drops(drops, eye, now);
        }

        // Everything the game lights: the map's lights as its behaviour
        // switches them, the lamp posts, the shots.
        shown_.effects().gather(*window_.renderer(), preview_level_.get(),
                                preview_->data(), eye, session.clock(),
                                session.behaviour(), &session.weapons());
    }

    view_projection_ = view * projection;
    retroeng::render::View camera(view * projection, clip_to_direction, eye);
    retroeng::render::Lens lens;
    lens.view = view;
    lens.fov_y = camera_.field_of_view();
    lens.aspect = aspect;
    lens.near = EditorCamera::near_plane;
    lens.far = EditorCamera::far_plane;
    camera.lens = lens;

    const std::optional<std::string> shot =
        screenshot ? screenshot : capture_.shot();
    console_->draw(window_.renderer()->target().height);
    reveal_.show(ViewReady::Yes);
    window_.renderer()->present(camera, sky, shot);
    reveal_.close_splash();
    retroeng::FrameCapture::mirror(screenshot, capture_.shot());
    if (screenshot) {
        retroeng::Log::info("Edit", "Screenshot: " + *screenshot);
    }
}

bool PreviewPlayer::hold(const std::string& name,
                         retroeng::platform::Input::State state) {
    if (!preview_ || !play_input_) {
        return false;
    }
    const int action = preview_->controls().actions.find(name);
    if (action < 0) {
        return false;
    }
    play_input_->hold(action, state);
    return true;
}

void PreviewPlayer::report() const {
    if (!preview_) {
        retroeng::Log::info("Preview", "report: no preview");
        return;
    }

    campaign::GameSession& session = preview_->session();
    char line[512] = {};
    const float yaw = session.player().yaw * degrees_per_radian;
    std::snprintf(line, sizeof(line),
                  "report: yaw %.1f, god %s, console %s, said \"%s\"",
                  static_cast<double>(yaw),
                  session.soldier().god ? "on" : "off",
                  console_->open() ? "open" : "closed",
                  console_->last_output().c_str());
    retroeng::Log::info("Preview", line);
}

}  // namespace skynet::editor
