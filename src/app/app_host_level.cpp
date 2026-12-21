// AppHost.EnterLevel: a map entered.

#include "app/app_host.h"

#include <chrono>
#include <cstdio>

#include "retroeng/core/prof.h"

#include "app/app_format.h"
#include "app/app_tools.h"
#include "app/app_zones.h"
#include "app/game_context.h"
#include "assets/mods/kept_surfaces.h"
#include "assets/mods/mod_content.h"
#include "audio/music_player.h"
#include "gameplay/campaign/game_session.h"
#include "gameplay/vehicles/vehicle_rig.h"
#include "net/dm_game.h"
#include "render/actors/enemy_renderer.h"
#include "render/enhanced/enhanced_effects.h"
#include "render/enhanced/look_lighting.h"
#include "render/level.h"
#include "render/weapons/view_model.h"
#include "render/weapons/weapon_renderer.h"
#include "ui/hud/dos_hud.h"
#include "world/baking/block_store.h"

namespace skynet::app {

namespace {

using campaign::GameSession;
using hud::DosHud;
using retroeng::Prof;

}  // namespace

// The session entered a map: the old level's GPU resources go, the new one is
// built and warmed behind the same frame, and the loop forgets the time the
// load took (no catch-up burst).
void AppHost::enter_level() {
    const auto zone = Prof::zone(AppZones::level_load);
    // The frames in flight read the old map: wait before it goes.
    change_world(WorldChange::Map);
    // The MODS screen's textures and models (its tables wait for a game's
    // start).
    apply_mods(false);
    // The map's mode: into the jeep or the HK when the mission rides
    // (AppHost.EnterLevel's vehicles.MapEntered, beside apply_mods).
    context_->vehicles().map_entered();
    release_level();

    GameSession& game = session();
    const std::chrono::steady_clock::time_point clock =
        std::chrono::steady_clock::now();
    // The baked block, when the store has a usable one for this map; else
    // Level::load bakes the map in memory.
    const std::shared_ptr<const baking::MapBlock> block =
        blocks_ ? blocks_->load(game.route().block_map()) : nullptr;
    // The robots are left out of the world mesh: the enemy renderer draws
    // them posed (AppHost.EnterLevel).
    {
        const auto build = Prof::zone(AppZones::level_build);
        level_ = Level::load(*renderer_, *data_, game.map_number(),
                             /*static_robots=*/false, block.get(),
                             /*edited=*/nullptr, &context_->kept());
    }
    // The night moon falls when shot (AppHost.cs: level.Moon = s.Moon).
    level_->moon = &game.moon();
    // Indoors, a sprite model stands on the floor under it (level.Floors =
    // s.World).
    level_->set_floors(&game.world());
    // G6: the map's baked bounced light, baked now at a first ENHANCED load
    // (irradiance_loader.cpp).
    // Interiors' roofed rooms get a floor (LookLighting::floored).
    level_->set_irradiance(enhanced::LookLighting::floored(
        irradiance_.load(*level_, data_, settings_.look),
        enhanced::LookLighting::preset_of(level_->number(),
                                          level_->outdoor())));
    loading_.stage("Building the robots...", 1.0f / 3.0f, ms_since(clock));
    {
        const auto robots = Prof::zone(AppZones::robot_meshes);
        robot_renderer_ = std::make_unique<actors::EnemyRenderer>(
            *renderer_, level_->textures(), level_->palette(), level_.get(),
            &context_->kept(), &world_gate_.clock(WorldChange::Session));
    }
    // The map is built: the surfaces it did not use go beyond the budget.
    context_->kept().trim();
    level_->detail = settings_.detail;
    level_->far_override = far_override_;
    // The automap index in the load, not on the first played frame
    // (AppHost.cs: PrepareAutomap). DM has no automap.
    if (dm() == nullptr) {
        loading_.stage("Preparing the map...", 1.0f / 2.0f, ms_since(clock));
        automap_.prepare(*level_, *data_);
    }

    loading_.stage("Preparing models...", 2.0f / 3.0f, ms_since(clock));
    {
        const auto warm = Prof::zone(AppZones::warm_up);
        apply_look(settings_);
    }
    loading_.stage("Preparing textures...", 5.0f / 6.0f, ms_since(clock));
    {
        const auto flush = Prof::zone(AppZones::upload_flush);
        renderer_->flush_uploads();
    }
    // G6: the map's reflection probes, read or captured
    // (reflection_loader.cpp).
    if (const std::optional<retroeng::render::ShadowQuality> lit =
            reflections_.load(*level_, probe_scene())) {
        lit_shadows_ = lit;
    }
    north_degrees_ = AppTools::north_offset(level_->map());
    level_entry_ = game.maps_entered();
    // The HD textures now on the GPU alone (HdPixels::Released) are let go with
    // the load (AppHost.cs: ModContent.TrimHanded).
    mods::ModContent::trim_handed();

    DosHud& panel = hud();
    panel.clear_messages();
    if (const std::string* entered = game.entered_line()) {
        panel.show_status(*entered);
    }

    play_level_music();

    std::printf("MAP.%03d: %s, %d models, %d sprites, %d enemies\n",
                level_->number(), level_->outdoor() ? "outdoor" : "indoor",
                level_->model_count(), level_->sprite_count(),
                level_->enemy_count());

    // The frames of the first seconds are watched: what a frame builds on first
    // use is charged to it (AppHost.cs's LoadHitches.Start).
    char label[16];
    std::snprintf(label, sizeof(label), "MAP.%03d", level_->number());
    load_hitches_.start(label, std::chrono::steady_clock::now());
    loading_.log(label);
    loading_.show(LoadingScreen::Show::shown);
    frame_times_.clear_perf();
}

void AppHost::release_level() {
    automap_.drop_level();
    // The robots' and the avatars' meshes live in the level's scope too.
    robot_renderer_.reset();
    avatars_.free();
    level_.reset();
    if (level_scope_marked_) {
        renderer_->release(level_scope_);
    }
    // The drops a mod draws as models were made in the map's scope (0.42.0):
    // they are made again on their next draw.
    context_->weapon_view().map_released();
    // The same for a mod's 3D gun in hand (its mesh and materials are made
    // inside a map's scope too; the C# keeps them in KeptSurfaces).
    context_->view_model().map_released();
    if (hud_art_in_level_scope_) {
        // The panel art changed on the last map went with its scope: made again
        // outside the next.
        hud().reload_art();
        context_->view_model().reload_art();
        hud_art_in_level_scope_ = false;
    }
    // DETAIL's HD texture size, then a mod's surfaces outlive the map (their
    // index textures are made before its mark: AppHost.EnterLevel).
    mods::ModContent::use_detail(settings_.detail);
    context_->kept().before_map();
    level_scope_ = renderer_->mark();
    level_scope_marked_ = true;
}

void AppHost::play_level_music() {
    const auto zone = Prof::zone(AppZones::music_start);
    // AppHost.cs: music.Play(s.InstanceMusic ?? MusicTracks.ForMap(level.Map)).
    if (options_.no_music || options_.no_sound) {
        return;
    }

    audio::MusicPlayer* music = context_->music();
    if (music == nullptr) {
        return;
    }
    if (const std::string* track = session().route().music()) {
        music->play(*track);
    } else {
        music->play_for_map(level_->map());
    }
}

ProbeScene AppHost::probe_scene() {
    return ProbeScene{*renderer_,
                      *effects_,
                      *data_,
                      settings_,
                      mods_.mounted(),
                      dm() != nullptr ? enhanced::PlayKind::Network
                                      : enhanced::PlayKind::Campaign,
                      session().behaviour(),
                      &session().weapons()};
}

}  // namespace skynet::app
