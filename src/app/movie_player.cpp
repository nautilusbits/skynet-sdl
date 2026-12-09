#include "app/movie_player.h"

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <cstdio>
#include <memory>
#include <optional>
#include <string_view>
#include <utility>

#include "retroeng/audio/mixer.h"
#include "retroeng/core/command_registry.h"
#include "retroeng/core/dev_console.h"
#include "retroeng/core/log.h"
#include "retroeng/platform/window.h"

#include "app/app_tools.h"
#include "app/options.h"
#include "assets/missions/mission_table.h"
#include "audio/movie_cues.h"
#include "audio/sound_bank.h"
#include "formats/game_data.h"
#include "formats/vid_file.h"
#include "gameplay/campaign/game_session.h"
#include "ui/menu/menu_input.h"
#include "ui/menu/menu_system.h"
#include "ui/menu/movie_screen.h"
#include "ui/menu/screens.h"

namespace skynet::app {

namespace {

using retroeng::Log;
using menu::MoviePlace;

constexpr std::string_view movie_extension = ".VID";
// The fixed movies (docs/game-logic/fmv-sequences.md): program start, Future
// Shock's new game, the campaign's end (SkyNET / Future Shock).
constexpr const char* opening_movie = "OPENING";
constexpr const char* begin_movie = "BEGIN";
constexpr const char* credits_movie = "CREDITS";
constexpr const char* end_movie = "END";
// The front end's idle time before the credits play (DOS: 0x168 BIOS ticks,
// FUN_0011e27c).
constexpr double idle_credits_seconds = 0x168 / 18.2065;

bool ends_with_vid(const std::string& name) {
    if (name.size() < movie_extension.size()) {
        return false;
    }
    const std::string tail = name.substr(name.size() - movie_extension.size());
    for (std::size_t i = 0; i < tail.size(); ++i) {
        if (std::toupper(static_cast<unsigned char>(tail[i])) !=
            movie_extension[i]) {
            return false;
        }
    }
    return true;
}

}  // namespace

MoviePlayer::MoviePlayer(Stage stage) : stage_(std::move(stage)) {}

bool MoviePlayer::play(const std::string& name, std::function<void()> then) {
    return play(name, std::move(then), MoviePlace::Centred);
}

bool MoviePlayer::play(const std::string& name, std::function<void()> then,
                       MoviePlace place) {
    const std::string file =
        ends_with_vid(name) ? name : name + std::string(movie_extension);
    const std::optional<std::string> path =
        formats::GameDataLocator::find_file(stage_.data().dir(), file);
    std::unique_ptr<formats::VidFile> vid =
        path ? formats::VidFile::open_file(*path) : nullptr;
    if (!vid) {
        Log::warn("Movie", file + (path ? ": does not parse" : ": not found"));
        if (then) {
            then();
        }
        return false;
    }

    // Future Shock's BEGIN / END have no sound blocks: their RAW cues instead.
    std::shared_ptr<const retroeng::audio::Sound> cues;
    audio::SoundBank* sounds = stage_.sounds();
    if (vid->audio_rate() == 0 && sounds != nullptr) {
        const std::string stem = file.substr(0, file.size() -
                                                    movie_extension.size());
        std::optional<retroeng::audio::Sound> track =
            audio::MovieCues::soundtrack(
                stem, *vid, [sounds](const std::string& clip) {
                    return sounds->get(clip);
                });
        if (track) {
            cues = std::make_shared<const retroeng::audio::Sound>(
                std::move(*track));
        }
    }

    const double sound =
        cues ? cues->frames() / static_cast<double>(cues->sample_rate())
             : static_cast<double>(vid->audio().size()) /
                   std::max(vid->audio_rate(), 1);
    char line[160];
    std::snprintf(line, sizeof line, "%s: %d frames, %.1f s, sound %.1f s%s",
                  file.c_str(), vid->frame_count(), vid->seconds(), sound,
                  cues ? " (cues)" : "");
    Log::info("Movie", line);

    retroeng::audio::Mixer* mixer = stage_.mixer;
    if (mixer != nullptr) {
        mixer->set_bus_paused(retroeng::audio::Bus::Music, true);
    }

    // The music comes back however it closes; then() only when it ended or
    // was skipped.
    auto* screen = new menu::MovieScreen(std::move(vid), mixer, std::move(then));
    screen->place = place;
    screen->soundtrack = std::move(cues);
    screen->released = [mixer] {
        if (mixer != nullptr) {
            mixer->set_bus_paused(retroeng::audio::Bus::Music, false);
        }
    };
    stage_.menu.push(screen);
    stage_.window.capture_mouse(retroeng::platform::Capture::Off);
    return true;
}

void MoviePlayer::play_opening() {
    if (!AppTools::is_interactive(stage_.options) ||
        AppTools::is_tool(stage_.options) || stage_.options.offscreen ||
        !stage_.allowed()) {
        return;
    }

    play(opening_movie);
}

void MoviePlayer::start_new_game(const missions::Mission& mission,
                                 std::function<void()> start) {
    const auto& missions = stage_.session().table().missions();
    const bool first =
        !missions.empty() && missions.front().number == mission.number;
    if (stage_.data().game() != formats::GameKind::FutureShock || !first ||
        !stage_.allowed()) {
        start();
        return;
    }

    play(begin_movie, std::move(start));
}

void MoviePlayer::play_briefing(const std::string& name, MoviePlace place) {
    if (stage_.allowed()) {
        play(name, nullptr, place);
    }
}

void MoviePlayer::won(const missions::Mission& mission) {
    won_.won(stage_.allowed() ? mission.win_movie : std::nullopt);
}

void MoviePlayer::play_won(campaign::MissionStart start,
                           std::function<void()> then) {
    const std::optional<std::string> movie = won_.take(start);
    if (!movie || !stage_.allowed()) {
        then();
        return;
    }

    play(*movie, std::move(then));
}

void MoviePlayer::campaign_end() {
    const std::optional<std::string> movie =
        won_.take(campaign::MissionStart::Next);
    if (!stage_.allowed()) {
        return;
    }

    const std::string end =
        stage_.data().game() == formats::GameKind::FutureShock ? end_movie
                                                               : credits_movie;
    auto play_end = [this, end] {
        play(end, [this] { stage_.quit_to_title(); });
    };
    if (!movie) {
        play_end();
        return;
    }

    play(*movie, play_end);
}

void MoviePlayer::idle_title(const menu::MenuInput& input, float seconds) {
    const bool touched = !input.control.empty() ||
                         !input.pad_control.empty() ||
                         input.pointer.has_value() || input.wheel != 0.0f ||
                         !input.typed.empty();
    const bool title =
        !stage_.menu.in_game() &&
        dynamic_cast<const menu::MainMenuScreen*>(stage_.menu.current()) !=
            nullptr;
    // Another window in front, or a minimised one, stops the count.
    if (touched || !stage_.window.has_focus() || stage_.window.minimised() ||
        !title || !AppTools::is_interactive(stage_.options) ||
        stage_.options.offscreen || !stage_.allowed()) {
        title_idle_ = 0.0;
        return;
    }

    title_idle_ += static_cast<double>(seconds);
    if (title_idle_ < idle_credits_seconds) {
        return;
    }

    title_idle_ = 0.0;
    play(credits_movie);
}

void MoviePlayer::register_command(
    retroeng::commands::CommandRegistry& commands,
    retroeng::commands::DevConsole& console) {
    commands.add(
        "movie", "movie NAME",
        [this, &console](
            const retroeng::commands::CommandArgs& args) -> std::string {
            if (args.is_empty()) {
                return "movie: a name (LOGO, OPENING, SEQ10...)";
            }

            if (!stage_.allowed()) {
                return "movie: not in a demo, recording or deathmatch";
            }

            // A data folder name only: a demo's replayed console lines must
            // not open a file elsewhere.
            const std::string& name = args[0];
            if (name.find("..") != std::string::npos ||
                name.find_first_of("/\\:") != std::string::npos) {
                return "movie: " + name + " is no movie name";
            }

            console.close();
            return play(name) ? "" : "movie: " + name + " not found";
        },
        "plays a .VID movie full screen (any key skips it)", {"vid"});
}

}  // namespace skynet::app
