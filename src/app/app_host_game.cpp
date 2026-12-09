// The game behind the menus: started, left, saved, loaded, switched to the
// other data set.

#include "app/app_host.h"

#include <algorithm>
#include <chrono>
#include <exception>
#include <filesystem>
#include <utility>
#include <vector>

#include "retroeng/audio/audio_device.h"
#include "retroeng/core/log.h"
#include "retroeng/core/prof.h"
#include "retroeng/platform/window.h"

#include "app/app_mode.h"
#include "app/app_modes.h"
#include "app/app_paths.h"
#include "app/app_zones.h"
#include "app/block_opening.h"
#include "app/game_context.h"
#include "app/hud_listener.h"
#include "app/movie_player.h"
#include "assets/missions/mission_file.h"
#include "assets/missions/mission_table.h"
#include "audio/music_player.h"
#include "formats/briefing.h"
#include "gameplay/campaign/game_session.h"
#include "gameplay/campaign/pilot.h"
#include "gameplay/campaign/save_game.h"
#include "gameplay/weapons/inventory.h"
#include "gameplay/weapons/weapon_system.h"
#include "net/dm_game.h"
#include "render/actors/enemy_renderer.h"
#include "ui/hud/dos_hud.h"
#include "ui/menu/menu_system.h"
#include "ui/menu/mission_screen.h"
#include "world/baking/block_store.h"

namespace skynet::app {

namespace {

using menu::MissionBriefing;
using missions::MissionFile;
using retroeng::Log;
using retroeng::platform::Capture;

}  // namespace

void AppHost::open_mission(const missions::Mission& mission,
                           const formats::Briefing* briefing, bool restart) {
    // The won mission's movie (0x11cff8), then the next mission's briefing
    // (kept: the movie outlives the session's pointer).
    std::optional<formats::Briefing> kept;
    if (briefing != nullptr) {
        kept = *briefing;
    }
    movies_->play_won(
        restart ? campaign::MissionStart::Restart
                : campaign::MissionStart::Next,
        [this, mission, kept = std::move(kept), restart] {
            show_mission(mission, kept ? &*kept : nullptr, restart);
        });
}

void AppHost::show_mission(const missions::Mission& mission,
                           const formats::Briefing* briefing, bool restart) {
    loading_.show(LoadingScreen::Show::shown);
    hud().clear_messages();
    // A script or a demo drives the game itself; no screen stands in its way
    // (--no-briefing: no mission screen; a demo playing goes on through it:
    // its ticks never stood still for one).
    if (!menu_ || options_.play_script || options_.no_briefing ||
        demos_.playing()) {
        return;
    }
    MissionBriefing info;
    info.game = data_->game();
    info.mission = mission.number;
    info.map = mission.start_map;
    if (briefing != nullptr) {
        info.briefing = *briefing;
    }
    info.restart = restart;
    info.statistics_header = campaign::MissionStats::header(
        session().briefing_stats(), session().texts().strings(),
        &session().pilot());
    info.pilot = session().pilot();
    info.statistics = campaign::MissionStats::rows(
        session().briefing_stats(), session().texts().strings());
    info.movie = mission.briefing_movie;
    menu_->open_mission(info);
    window_.capture_mouse(Capture::Off);
}

void AppHost::offer_restart() {
    if (options_.play_script || demos_.playing()) {
        return;
    }

    menu_->open_restart();
    window_.capture_mouse(Capture::Off);
}

bool AppHost::movies_allowed() const {
    return !demos_.playing() && !demos_.recording() && capture_ == nullptr &&
           dm() == nullptr;
}

void AppHost::play_title_music() {
    if (!options_.no_music && !options_.no_sound &&
        context_->music() != nullptr) {
        context_->music()->play_title();
    }
}

void AppHost::show_title() {
    set_mode(make_title_mode());
    menu_->open_title();
    window_.capture_mouse(Capture::Off);
    play_title_music();
}

void AppHost::show_network(NetRole role,
                           const std::optional<std::string>& toast) {
    set_mode(make_title_mode());
    menu_->open_network(role == NetRole::joined);
    if (toast) {
        menu_->show_toast(*toast);
    }
    window_.capture_mouse(Capture::Off);
    play_title_music();
}

void AppHost::stop_demos(const std::string& why) { demos_.stop(why); }

void AppHost::free_avatars() {
    change_world(WorldChange::Dm);
    avatars_.free();
}

void AppHost::restart_mission() {
    // The box freed the mouse; the briefing, if shown, frees it again.
    resume_game();
    session().restart_mission();
}

void AppHost::quit_to_title() {
    movies_->drop_won();
    const bool watching = net_.replaying();
    stop_demos("the game was left");
    if (watching) {
        show_title();
        return;
    }

    // QUIT in a deathmatch leaves it (the host's closes it for everybody) and
    // goes back to the network screen it came from.
    if (dm() != nullptr) {
        const NetRole role = dm()->is_host() ? NetRole::host : NetRole::joined;
        net_.leave();
        show_network(role, std::nullopt);
        return;
    }

    // The title is SkyNET's: Future Shock's context goes, SkyNET's comes back.
    if (data_->game() != home_game_) {
        switch_game(home_game_);
    }

    show_title();
}

void AppHost::start_mission(formats::GameKind game, int number,
                            const campaign::Pilot& pilot) {
    movies_->drop_won();
    stop_demos("a new game started");
    if (game != data_->game() && !switch_game(game)) {
        menu_->open_title();
        menu_->show_toast(game == formats::GameKind::FutureShock
                              ? "FUTURE SHOCK DATA DOES NOT OPEN"
                              : "SKYNET DATA DOES NOT OPEN");
        return;
    }
    const std::optional<missions::Mission> mission =
        session().table().by_number(number);
    if (!mission) {
        return;
    }
    apply_mods(true);
    // A new game: the start kit, full health, the dialog's name and call
    // sign.
    session().weapons().inventory().reset();
    session().pilot() = pilot;
    // Future Shock's campaign opens with BEGIN first (0x11cb23).
    movies_->start_new_game(*mission, [this, start = *mission] {
        session().start_mission(start);
        set_mode(make_play_mode());
    });
}

bool AppHost::save_game(int slot) {
    const auto zone = retroeng::Prof::zone(AppZones::save_game);
    if (dm() != nullptr) {
        // main.gd save_to_slot under Net.
        menu_->show_toast("NO SAVING IN A NETWORK GAME");
        return false;
    }

    if (!session().can_save()) {
        static constexpr const char* phases[] = {"Playing", "Complete",
                                                 "Failed", "CampaignOver"};
        const int phase = static_cast<int>(session().phase());
        Log::info("Save", "Save to slot " + std::to_string(slot) +
                              ": not now (" +
                              phases[std::clamp(phase, 0, 3)] + ")");
        menu_->show_toast("CANNOT SAVE NOW");
        return false;
    }

    const campaign::SaveGame save = session().capture();
    const std::optional<std::string> error =
        context_->slots().write(slot, save);
    if (error) {
        Log::error("Save", "Save to slot " + std::to_string(slot) +
                               " failed: " + *error);
        menu_->show_toast("SAVE FAILED");
        return false;
    }

    Log::info("Save", "Saved slot " + std::to_string(slot) + ": " +
                          save.label());
    return true;
}

bool AppHost::load_game(int slot) {
    const auto zone = retroeng::Prof::zone(AppZones::load_game);
    // A game loaded: a demo under way stops with it (AppHost's OnLoadGame).
    stop_demos("a game was loaded");
    if (dm() != nullptr) {
        // main.gd load_from_slot under Net: a save would leave the arena under
        // the wire.
        menu_->show_toast("NO LOADING IN A NETWORK GAME");
        hud().show_status("NO LOADING IN A NETWORK GAME");
        return false;
    }

    // LOAD on a slot (or F7): the saved game restored and play resumed on its
    // map; a slot that does not read leaves the game (or the title) as it was,
    // with the reason on the toast or the status line.
    try {
        session().load(context_->slots().read(slot));
    } catch (const campaign::SaveFormatException& error) {
        Log::error("Save", "Load slot " + std::to_string(slot) + ": " +
                               error.what());
        if (level_ == nullptr) {
            if (data_->game() != home_game_) {
                // A Future Shock save from the title that does not read:
                // SkyNET's title again.
                switch_game(home_game_);
            }
            menu_->open_title();
            menu_->show_toast("LOAD FAILED");
        } else {
            hud().show_status("LOAD FAILED");
        }
        return false;
    }

    hud().show_status("GAME LOADED");
    set_mode(make_play_mode());
    resume_game();
    return true;
}

// ---- NEW GAME -> FUTURE SHOCK (AppHost.SwitchGame) ------------------------

bool AppHost::switch_game(formats::GameKind kind) {
    const auto zone = retroeng::Prof::zone(AppZones::switch_game);
    // The game's data, the context and the level go: wait for the frames in
    // flight that read them.
    change_world(WorldChange::Session);
    std::optional<std::string> dir;
    if (kind == home_game_) {
        dir = home_dir_;
    } else if (kind == formats::GameKind::FutureShock) {
        dir = future_shock_dir_;
    }
    std::unique_ptr<formats::GameData> next;
    if (dir) {
        next = formats::GameData::open(*dir, home_dir_);
    }
    if (!next || next->game() != kind) {
        Log::error("App", std::string(kind == formats::GameKind::FutureShock
                                          ? "FutureShock"
                                          : "SkyNet") +
                              ": no data to switch to");
        return false;
    }

    const std::chrono::steady_clock::time_point clock =
        std::chrono::steady_clock::now();
    // The vehicle's engine loop belongs to the game that goes.
    engine_sound_.reset();

    drop_level();
    automap_.drop_data();
    scope_.drop_data();
    hit_flash_.drop_data();
    // The old game's context (its GPU scope included) goes before the new
    // data's.
    context_.reset();
    data_ = std::move(next);
    make_context(kind);

    // The session's listener and the new data's blocks.
    listener_->hud = &context_->hud();
    session().set_listener(listener_.get());
    // ROBOT AI IMPROVED's nav bakes are kept beside the game's other
    // caches (NavCache).
    session().map_robots().set_nav_cache_folder(
        (executable_folder() / "cache").u8string());
    blocks_.reset();
    blocks_ = open_blocks(*data_, mods_.folder(), loading_);
    attach_blocks();

    apply_settings(settings_);
    level_scope_ = renderer_->mark();
    level_scope_marked_ = true;
    // A new game's context: the art is the fresh one's (AppHost.cs: the flag
    // is cleared with the level).
    hud_art_in_level_scope_ = false;
    if (loop_ != nullptr) {
        loop_->reset();
    }

    Log::info("App", "Data: " +
                         std::string(data_->game() == formats::GameKind::FutureShock
                                         ? "FutureShock"
                                         : "SkyNet") +
                         " in a folder named " +
                         std::filesystem::u8path(data_->dir()).filename().u8string() +
                         " (" +
                         std::to_string(static_cast<int>(
                             std::chrono::duration<double, std::milli>(
                                 std::chrono::steady_clock::now() - clock)
                                 .count())) +
                         " ms to switch)");
    return data_->game() == kind;
}

void AppHost::drop_level() {
    automap_.drop_level();
    level_.reset();
    robot_renderer_.reset();
    avatars_.free();
    if (level_scope_marked_) {
        renderer_->release(level_scope_);
        level_scope_marked_ = false;
    }
    // The map's scene state goes with it (no map until the new game enters
    // one).
    renderer_->set_shade_table(retroeng::render::TextureHandle::none());
    renderer_->set_fog(std::nullopt);
    renderer_->set_plane_remap(std::nullopt);
    renderer_->set_plane_grade(std::nullopt);
}

void AppHost::make_context(formats::GameKind kind) {
    try {
        context_ = GameContext::create(
            *data_, *renderer_, device_ ? &device_->mixer() : nullptr,
            settings_.hud_art);
    } catch (const std::exception& error) {
        // The new game's data broke halfway: home again (SkyNET's data opened
        // once already).
        Log::error("App", std::to_string(static_cast<int>(kind)) + ": " +
                              error.what());
        data_ = formats::GameData::open(home_dir_);
        context_ = GameContext::create(
            *data_, *renderer_, device_ ? &device_->mixer() : nullptr,
            settings_.hud_art);
    }
}

std::optional<AppHost::TitleSlot> AppHost::title_slot(int slot) const {
    // The page's folder: the home game's saves, then Future Shock's.
    using campaign::SaveSlots;
    std::vector<std::pair<formats::GameKind, std::string>> folders{
        {home_game_, SaveSlots::default_folder(home_game_)}};
    if (future_shock_dir_) {
        folders.emplace_back(
            formats::GameKind::FutureShock,
            SaveSlots::default_folder(formats::GameKind::FutureShock));
    }

    const int page = slot / SaveSlots::count;
    const int bar = slot % SaveSlots::count;
    if (slot < 0 || page >= static_cast<int>(folders.size())) {
        return std::nullopt;
    }
    const auto& [kind, folder] = folders[static_cast<std::size_t>(page)];
    const std::optional<std::string> label = SaveSlots(folder).label(bar);
    if (!label) {
        return std::nullopt;
    }
    return TitleSlot{kind, *label, bar};
}

void AppHost::attach_blocks() {
    campaign::GameSession& game = session();
    // A map change frees the left map's robots and terrain, which a frame in
    // flight on the build thread still reads (C#'s GC kept them alive): wait.
    game.before_change = [this] { change_world(WorldChange::Map); };
    baking::BlockStore* store = blocks_.get();
    if (store == nullptr) {
        game.blocks = nullptr;
        game.missions = nullptr;
        return;
    }
    game.blocks = [store](int map) { return store->load(map); };
    game.missions =
        [store](const missions::Mission& mission)
        -> std::shared_ptr<MissionFile> {
        std::optional<MissionFile> file = store->load_mission(mission.number);
        if (!file) {
            return nullptr;
        }
        return std::make_shared<MissionFile>(std::move(*file));
    };
}

}  // namespace skynet::app
