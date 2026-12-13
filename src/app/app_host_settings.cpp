// The settings applied to the window, the renderer, the session and the views
// (AppHost.ApplySettings, ApplyMods, ApplyLook).

#include "app/app_host.h"

#include <algorithm>
#include <cstdio>
#include <vector>

#include "retroeng/audio/audio_device.h"
#include "retroeng/core/log.h"
#include "retroeng/platform/bindings.h"
#include "retroeng/platform/key_binds.h"
#include "retroeng/render/bitmap_font.h"
#include "retroeng/render/console_view.h"

#include "app/app_paths.h"
#include "app/app_tools.h"
#include "app/game_context.h"
#include "app/touch_places.h"
#include "audio/music_player.h"
#include "audio/sound_bank.h"
#include "gameplay/campaign/game_session.h"
#include "gameplay/enemies/difficulty.h"
#include "gameplay/vehicles/vehicle_rig.h"
#include "gameplay/weapons/weapon_system.h"
#include "net/dm_game.h"
#include "render/actors/enemy_renderer.h"
#include "render/enhanced/enhanced_effects.h"
#include "render/enhanced/look_lighting.h"
#include "render/level.h"
#include "render/weapons/view_model.h"
#include "render/weapons/weapon_renderer.h"
#include "ui/hud/dos_hud.h"
#include "ui/menu/menu_system.h"
#include "ui/menu/view_styles.h"

namespace skynet::app {

namespace {

using enhanced::LookLighting;
using retroeng::Log;
using retroeng::platform::Rebind;
using retroeng::render::BitmapFont;
using retroeng::render::Renderer;
using settings::MenuSettings;

}  // namespace

void AppHost::apply_settings(const MenuSettings& settings) {
    // The settings change the level, the drawers and the renderer's scene
    // state a frame build reads.
    change_world(WorldChange::View);
    display_.apply_window(settings);
    renderer_->set_render_scale(settings.render_scale);
    renderer_->set_gamma(settings.gamma());
    display_.apply_vsync(*renderer_, settings);
    menu::ViewStyles::apply(*renderer_, settings);
    settings.apply_look(*input_);
    TouchPlaces::apply(settings, *controls_, window_);
    apply_to_session(settings);
    apply_hud_art(settings);
    dev_overlay_.apply(settings);
    apply_sound(settings);
    if (level_) {
        level_->detail = settings.detail;
        level_->far_override = far_override_;
    }
    stereo_.apply(settings);
    // On the title the quit game's map is hidden: its models, guns and
    // textures wait for the next map's load (enter_level), so a MODS tap only
    // mounts (seconds on a phone otherwise).
    const bool hidden = menu_ != nullptr && !menu_->in_game() &&
                        menu_->current() != nullptr &&
                        !menu_->current()->over_game() && dm() == nullptr;
    apply_look(settings, hidden ? LookScope::renderer : LookScope::map);
    // A MODS change on the title (no game running) comes in at once, tables
    // and all.
    if (menu_ && !menu_->in_game() && dm() == nullptr) {
        apply_mods(true);
    }
}

void AppHost::apply_to_session(const MenuSettings& settings) {
    // A hit shakes the pad by what it took (a 1000-point soldier: 250 points
    // is a full shake; AppHost.ApplySettings's soldier.Wounded).
    session().soldier().wounded =
        settings.pad_vibration
            ? std::function<void(float)>([this](float taken) {
                  window_.rumble(std::clamp(taken / 250.0f, 0.25f, 1.0f),
                                 std::clamp(taken / 400.0f, 0.1f, 0.8f),
                                 static_cast<int>(std::clamp(
                                     120.0f + taken, 120.0f, 400.0f)));
              })
            : std::function<void(float)>();

    session().set_difficulty(enemies::Difficulty::of(settings.difficulty));
    // A demo playing keeps the ROBOT AI and FULL PICKUPS it was recorded with
    // (its events change them). ROBOT AI IMPROVED's nav bakes are kept beside the
    // game's other caches (NavCache); the folder is set again here so a bake
    // asked for below already knows where.
    session().map_robots().set_nav_cache_folder(
        (executable_folder() / "cache").u8string());
    if (!demos_.playing()) {
        session().set_robot_ai(settings.robot_ai);
        session().full_pickups = settings.full_pickups;
    }
}

void AppHost::apply_hud_art(const MenuSettings& settings) {
    // The art set changed while a level's scope was open: the new art's GPU
    // objects belong to that scope and go with it, so they are made again after
    // the release (AppHost.cs's hudArtInLevelScope).
    hud_art_in_level_scope_ |=
        level_ != nullptr && context_->hud().art_set() != settings.hud_art;
    context_->hud().set_art_set(settings.hud_art);
    context_->view_model().set_art_set(settings.hud_art);
    // The console and the developer overlay draw in the HUD's text font, which
    // the art set replaces.
    if (console_) {
        BitmapFont* font = context_->hud().text_font();
        console_line_height_ = font != nullptr ? font->line_height() : 0;
        console_view_ = font != nullptr
                            ? std::make_unique<retroeng::render::ConsoleView>(
                                  *renderer_, *font)
                            : nullptr;
        dev_overlay_.use_font(*renderer_, font);
    }
}

void AppHost::apply_sound(const MenuSettings& settings) {
    if (context_->music() != nullptr) {
        context_->music()->set_volume(
            audio::MusicPlayer::default_volume * settings.music_gain());
        sound_font_.apply(*context_->music(), settings);
    }
    if (device_) {
        device_->mixer().set_bus_gain(retroeng::audio::Bus::Effects,
                                      settings.sound_gain());
    }
}

void AppHost::apply_mods(bool tables) {
    // The textures and models change what a frame build reads.
    change_world(WorldChange::Mods);
    mods_.apply(settings_.mods, tables);
}

void AppHost::apply_look(const MenuSettings& settings, LookScope scope) {
    // The look changes the renderer's scene state a frame build reads.
    change_world(WorldChange::View);
    const bool enhanced =
        settings.look == Look::Enhanced && level_ != nullptr;

    std::optional<retroeng::render::Lighting> lighting;
    if (enhanced) {
        // G6: the options' light with the map's baked bounce, probes and lit
        // haze (LookLighting::for_level(Level, MenuSettings)).
        lighting = LookLighting::for_level(*level_, settings);
    }

    renderer_->set_lighting(lighting);
    // ENHANCED muffles robots behind walls and floors; ORIGINAL keeps DOS's
    // sound.
    if (audio::SoundBank* sounds = context_->sounds()) {
        sounds->rules = settings.look == Look::Enhanced
                            ? audio::SoundBank::Rules::Enhanced
                            : audio::SoundBank::Rules::Dos;
    }
    // ENHANCED softens the jeep's tilt; ORIGINAL keeps DOS's whole angle.
    context_->vehicles().controller().tilt =
        settings.look == Look::Enhanced ? vehicles::JeepTilt::Softened
                                        : vehicles::JeepTilt::Dos;
    // The capture's copy (it must not read the renderer's).
    lit_shadows_.reset();
    if (lighting) {
        lit_shadows_ = lighting->shadow_quality;
    }
    // BRIGHTNESS is the enhanced look's exposure: the gamma pass stays off.
    renderer_->set_gamma(enhanced ? Renderer::default_gamma : settings.gamma());
    renderer_->set_anti_aliasing(
        enhanced ? settings.anti_aliasing : retroeng::render::AntiAliasing::Off);
    // TEXTURE FILTER; the upscale: sharp for the original look.
    renderer_->set_texture_filtering(settings.texture_filtering);
    renderer_->set_scale_filter(settings.scale_filter());
    if (level_ != nullptr) {
        enhanced::EnhancedEffects::apply(
            *level_, settings.light_budget, settings.particles,
            &context_->weapon_view());
    }
    context_->weapon_view().apply(lighting);
    if (level_ == nullptr || scope == LookScope::renderer) {
        return;
    }

    apply_map_look(settings, lighting);
}

void AppHost::apply_map_look(
    const MenuSettings& settings,
    const std::optional<retroeng::render::Lighting>& lighting) {
    level_->apply(settings.look,
                  settings.black_sky ? SkyFill::Black : SkyFill::Dos);
    if (lighting) {
        log_look(settings, *lighting);
    }

    // The materials the new light draws with, made before the first frame.
    std::vector<retroeng::render::Material> materials = level_->materials();
    std::vector<retroeng::render::Material> weapons =
        context_->weapon_view().preload(session().weapons().table());
    materials.insert(materials.end(), weapons.begin(), weapons.end());
    if (robot_renderer_) {
        std::vector<retroeng::render::Material> robots =
            robot_renderer_->materials();
        materials.insert(materials.end(), robots.begin(), robots.end());
    }
    if (lighting) {
        for (const retroeng::render::Material& material : materials) {
            renderer_->prepare(material);
        }
    }
    renderer_->warm_up(materials);
    if (robot_renderer_) {
        robot_renderer_->warm_up();
    }

    // The arena's avatar meshes, all built at the load (AppHost's
    // PrepareAvatars): "PREPARING PLAYER MODELS n/N" while they take.
    if (dm() == nullptr) {
        return;
    }
    // The map's drawer, made once per map (the look's change above drained
    // the frame build).
    LoadProgress progress = loading_.progress("PREPARING PLAYER MODELS");
    const std::vector<retroeng::render::Material> avatars = avatars_.prepare(
        *renderer_, session().data(), *dm(), *level_, progress);
    loading_.log("Avatar meshes");
    if (lighting) {
        for (const retroeng::render::Material& material : avatars) {
            renderer_->prepare(material);
        }
    }
    renderer_->warm_up(avatars);
}

void AppHost::log_look(const MenuSettings& settings,
                       const retroeng::render::Lighting& lighting) {
    const enhanced::LightPreset preset =
        LookLighting::preset_of(level_->number(), level_->outdoor());
    const char* preset_name = preset == enhanced::LightPreset::Dusk
                                  ? "Dusk"
                                  : (preset == enhanced::LightPreset::Night
                                         ? "Night"
                                         : "Interior");
    char line[256];
    std::snprintf(
        line, sizeof(line),
        "Enhanced: %s, light along %.2f %.2f %.2f, haze %.2f; shadows %d, "
        "AA %d, lights %d, ambient %d%%, particles %d",
        preset_name, static_cast<double>(lighting.sun_direction.x),
        static_cast<double>(lighting.sun_direction.y),
        static_cast<double>(lighting.sun_direction.z),
        static_cast<double>(level_->haze_colour().x),
        static_cast<int>(lighting.shadow_quality),
        static_cast<int>(renderer_->anti_aliasing()),
        level_->light_budget, settings.ambient,
        static_cast<int>(settings.particles));
    Log::info("Render", line);
}

void AppHost::save_key_binds() {
    // bind / unbind: the key binds and every action's keys into the settings
    // file; the rest of the file as it is on disk.
    settings_.command_binds = key_binds_->lines();
    settings_.bindings = Rebind::snapshot(*bindings_);
    if (!AppTools::is_interactive(options_)) {
        return;
    }

    MenuSettings stored = settings::SettingsStore::load(settings_path_);
    stored.command_binds = settings_.command_binds;
    stored.bindings = settings_.bindings;
    settings::SettingsStore::save(stored, settings_path_);
}

}  // namespace skynet::app
