#include "app/net_play.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <utility>
#include <vector>

#include "retroeng/core/command_registry.h"
#include "retroeng/core/log.h"
#include "retroeng/core/net_demo.h"
#include "retroeng/platform/input.h"

#include "app/demo_clock.h"
#include "app/play_host.h"
#include "gameplay/campaign/game_session.h"
#include "gameplay/player/player_controller.h"
#include "gameplay/weapons/inventory.h"
#include "gameplay/weapons/weapon_system.h"
#include "net/dm_game.h"
#include "net/net_demo.h"
#include "world/missions/vehicle_mode.h"
#include "ui/hud/dos_hud.h"
#include "ui/menu/menu_system.h"
#include "ui/menu/net_screens.h"

namespace skynet::app {

namespace {

namespace commands = retroeng::commands;
using retroeng::Log;
using retroeng::platform::Input;
using retroeng::platform::RawKey;

}  // namespace

NetPlay::NetPlay(PlayHost& host, DemoClock& clock)
    : host_(host), clock_(clock) {}

NetPlay::~NetPlay() = default;

bool NetPlay::replaying() const {
    return dm_ != nullptr && dm_->replay() != nullptr;
}

bool NetPlay::connecting() const {
    return dm_ != nullptr && !dm_->is_host() && !dm_->level_up();
}

std::optional<std::string> NetPlay::start(const net::DmRunOptions& run,
                                          From from) {
    host_.stop_demos("a network game started");
    if (dm_) {
        drop();
    }

    // The port has one game's data folder; Future Shock's context switch
    // (SwitchGame) comes with the second folder.
    ended_.reset();
    if (from == From::menu) {
        // A fresh kit, as a new game's.
        host_.session().weapons().inventory().reset();
    }

    std::string error;
    std::unique_ptr<net::DmGame> started =
        run.host_map
            ? net::DmGame::start_host(host_.session(), run, &error)
            : net::DmGame::start_client(host_.session(), run, &error);
    if (!started) {
        return error.empty() ? std::string("The network game did not start.")
                             : error;
    }

    dm_ = std::move(started);
    wire();

    host_.enter_mode(RunMode::deathmatch);
    if (from == From::menu && dm_->is_host()) {
        host_.hud().clear_messages();
        host_.resume_game();
    }
    return std::nullopt;
}

void NetPlay::wire() {
    dm_->lines().status = [this](const std::string& text, std::uint8_t colour) {
        host_.hud().show_status(text, colour);
    };
    dm_->ended = [this](const std::string& reason) { ended_ = reason; };
    dm_->register_commands(host_.commands());
}

void NetPlay::drop() {
    // The frame build may still draw the arena's bodies through the avatar
    // drawer (C#'s GC kept it alive): wait, then the drawer goes before the
    // game whose models it draws.
    host_.free_avatars();
    dm_->dispose();
    dm_.reset();
}

void NetPlay::leave() {
    if (dm_) {
        drop();
    }
    ended_.reset();
}

void NetPlay::frame(float seconds) {
    if (!dm_) {
        return;
    }

    if (net::NetDemoPlayer* replay = dm_->replay()) {
        replay_frame(*replay, seconds);
        return;
    }

    dm_->frame(seconds);
    // A client that joined from the join screen goes in once the arena is
    // up; a game the server ended (or a join that failed) goes back to the
    // network screen it came from, saying why.
    if (!dm_->is_host() && dm_->level_up() && !ended_) {
        if (dynamic_cast<const menu::NetJoinScreen*>(host_.menu().current()) !=
            nullptr) {
            host_.menu().close();
            host_.hud().clear_messages();
            host_.resume_game();
        }
    }

    if (!ended_) {
        return;
    }

    host_.stop_demos("the network game ended");
    const NetRole role = dm_->is_host() ? NetRole::host : NetRole::joined;
    drop();
    std::string reason = std::move(*ended_);
    ended_.reset();
    for (char& c : reason) {
        c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    }
    host_.show_network(role, reason);
}

void NetPlay::time_replay() {
    clock_.timed = true;
    timed_frames_ = 0;
    host_.use_vsync(retroeng::render::VSync::Off);
}

std::string NetPlay::timed_rate() const {
    const double seconds = std::chrono::duration<double>(
                               std::chrono::steady_clock::now() - timed_start_)
                               .count();
    char rate[96];
    std::snprintf(rate, sizeof rate,
                  "; timedemo %d frames in %.2f s = %.1f fps", timed_frames_,
                  seconds, timed_frames_ / std::max(seconds, 1e-6));
    return rate;
}

void NetPlay::replay_frame(net::NetDemoPlayer& replay, float seconds) {
    // Timed from its first frame on, a tick of the game each.
    if (clock_.timed) {
        if (timed_frames_ == 0) {
            timed_start_ = std::chrono::steady_clock::now();
        }
        ++timed_frames_;
        seconds = campaign::GameSession::dt;
    }

    dm_->frame(clock_.paused || clock_.over
                   ? 0.0f
                   : static_cast<float>(seconds * clock_.speed));
    if (!replay.done() || replay.time < replay.length() || clock_.over) {
        return;
    }

    clock_.over = true;
    char line[160];
    std::snprintf(line, sizeof line, "%s: %.1f s played", clock_.name.c_str(),
                  replay.length());
    Log::info("Demo", clock_.timed ? line + timed_rate() : std::string(line));
    host_.hud().show_status("DEMO OVER");
    if (clock_.quits) {
        host_.quit();
    }
}

bool NetPlay::keys(Input& input) {
    if (!dm_) {
        return false;
    }

    if (dm_->replay() != nullptr) {
        if (!replay_keys(input)) {
            return false;
        }
        input.withhold();
        return true;
    }

    if (dm_->chat().is_open()) {
        chat_keys(input);
        input.withhold();
        return true;
    }

    // On the end-of-round screen the host's ENTER starts a new round.
    if (dm_->round_over()) {
        if (!input.was_pressed(RawKey::Enter)) {
            return false;
        }

        dm_->restart();
        input.withhold();
        return true;
    }

    if (!input.was_pressed(RawKey::T) && !input.was_pressed(RawKey::Enter)) {
        return false;
    }

    dm_->chat().open();
    input.withhold();
    return true;
}

bool NetPlay::replay_keys(Input& input) {
    // PageDown / PageUp follow the next / previous player, End changes the
    // camera.
    if (input.was_pressed(RawKey::PageDown) ||
        input.was_pressed(RawKey::PageUp)) {
        const int step = input.was_pressed(RawKey::PageDown) ? 1 : -1;
        host_.hud().show_status("FOLLOWING " +
                                dm_->demo_view()->follow_next(step));
        return true;
    }

    if (!input.was_pressed(RawKey::End)) {
        return false;
    }

    net::DmDemoView::Camera& camera = dm_->demo_view()->camera;
    camera = static_cast<net::DmDemoView::Camera>(
        (static_cast<int>(camera) + 1) % 3);
    const char* names[] = {"FIRST PERSON", "CHASE", "FREE"};
    host_.hud().show_status(std::string(names[static_cast<int>(camera)]) +
                            " CAMERA");
    return true;
}

void NetPlay::chat_keys(Input& input) {
    dm_->chat().type(input.typed());
    if (input.was_pressed(RawKey::Backspace)) {
        dm_->chat().erase();
    }

    if (input.was_pressed(RawKey::Enter)) {
        dm_->submit_chat();
    } else if (input.was_pressed(RawKey::Escape)) {
        dm_->chat().close();
    }
}

std::optional<std::string> NetPlay::start_replay(const std::string& name,
                                                 const std::string& path) {
    retroeng::NetDemoData data;
    try {
        data = retroeng::NetDemoFile::read(path);
    } catch (const std::exception& error) {
        return name + ": " + error.what();
    }

    std::vector<std::string> warnings;
    if (const std::optional<std::string> why = net::NetDemo::refusal(
            data, &host_.data(), warnings)) {
        return name + ": " + *why;
    }
    for (const std::string& warning : warnings) {
        Log::warn("Demo", name + ": " + warning);
    }

    if (dm_) {
        drop();
    }
    replay_.reset();
    host_.session().weapons().inventory().reset();
    replay_ = std::make_unique<net::NetDemoPlayer>(
        std::make_shared<retroeng::NetDemoData>(std::move(data)));
    std::unique_ptr<net::DmGame> started =
        net::DmGame::start_replay(host_.session(), *replay_);
    if (!started) {
        replay_.reset();
        return name + ": the arena does not load";
    }

    dm_ = std::move(started);
    wire();
    ended_.reset();
    clock_.name = name;
    clock_.paused = false;
    clock_.over = false;
    host_.menu().close();
    host_.hud().clear_messages();
    // The first keyframe loads the arena at once.
    dm_->frame(0.0f);
    if (host_.session().map_file() == nullptr) {
        const std::string map = replay_->demo
                                    ->field(net::NetDemo::key_map)
                                    .value_or("");
        drop();
        replay_.reset();
        return name + ": the arena MAP." + map + " does not load";
    }

    host_.enter_mode(RunMode::deathmatch);
    host_.resume_game();
    char text[256];
    std::snprintf(text, sizeof text,
                  "Playing the network demo %s: %.1f s, %zu keyframes, "
                  "MAP.%d '%s', recorded by %s %s (player %d)",
                  path.c_str(), replay_->length(),
                  replay_->keyframe_times().size(),
                  std::atoi(replay_->demo->field(
                                net::NetDemo::key_map)
                                .value_or("0")
                                .c_str()),
                  replay_->demo->field(net::NetDemo::key_arena)
                      .value_or("")
                      .c_str(),
                  replay_->demo->field(net::NetDemo::key_role)
                      .value_or("")
                      .c_str(),
                  replay_->demo->field(net::NetDemo::key_local_name)
                      .value_or("")
                      .c_str(),
                  replay_->local_id);
    Log::info("Demo", text);
    return std::nullopt;
}

std::optional<std::string> NetPlay::start_recording(const std::string& path) {
    if (dm_ == nullptr) {
        return std::string("No network game to record");
    }

    if (const std::string why = dm_->start_recording(path, &host_.data());
        !why.empty()) {
        return why;
    }

    Log::info("Demo", "Recording the network game to " + path);
    return std::nullopt;
}

std::optional<std::string> NetPlay::stop_demo(
    const std::optional<std::string>& why) {
    std::optional<std::string> said;
    if (dm_ == nullptr) {
        return said;
    }

    if (std::unique_ptr<net::NetDemoRecorder> net_recording =
            dm_->stop_recording()) {
        try {
            const std::string path = net_recording->save();
            char line[192];
            std::snprintf(line, sizeof line,
                          "Recorded %.1f s of the network game to %s",
                          net_recording->seconds(), path.c_str());
            said = line;
            Log::info("Demo", *said + (why ? " (" + *why + ")" : ""));
        } catch (const std::exception& error) {
            said = "The demo was not written: " +
                   std::string(error.what());
            Log::error("Demo", *said);
        }
    }

    if (net::NetDemoPlayer* net_playback = dm_->replay()) {
        char line[192];
        std::snprintf(line, sizeof line,
                      "%s: stopped at %.1f of %.1f s",
                      clock_.name.c_str(), net_playback->time,
                      net_playback->length());
        said = line;
        if (why) {
            Log::info("Demo", *said + " (" + *why + ")");
        }

        drop();
        replay_.reset();
        clock_.paused = false;
        clock_.over = false;
        clock_.timed = false;
        host_.session().player().noclip = false;
        if (why && *why == "stop") {
            host_.show_title();
        }
    }
    return said;
}

void NetPlay::register_commands(commands::CommandRegistry& registry) {
    registry.add(
        "demoseek", "demoseek <seconds | +seconds | -seconds>",
        [this](const commands::CommandArgs& args) {
            return replaying() ? seek(args.word(0))
                               : std::string("No network demo is playing");
        },
        "network demos: jumps to the keyframe at or before a time (keyframes "
        "every 10 s)");
    registry.add(
        "democam", "democam [first|chase|free]",
        [this](const commands::CommandArgs& args) {
            return replaying() ? turn_camera(args.optional_word(0))
                               : std::string("No network demo is playing");
        },
        "network demos: the followed player's eye, behind them, or a free "
        "camera (no argument: the next; End in the game)");
    registry.add(
        "demofollow", "demofollow [next|prev|jeep|hk|<id>]",
        [this](const commands::CommandArgs& args) {
            if (!replaying()) {
                return std::string("No network demo is playing");
            }

            std::string word = args.optional_word(0).value_or("next");
            for (char& c : word) {
                c = static_cast<char>(
                    std::tolower(static_cast<unsigned char>(c)));
            }
            if (word == "next" || word == "prev") {
                return "following " + dm_->demo_view()->follow_next(
                                          word == "next" ? 1 : -1);
            }

            // The next driver of a jeep or an HK (a video's vehicle shot).
            if (word == "jeep" || word == "hk") {
                const auto mode = word == "jeep" ? missions::VehicleMode::Jeep
                                                 : missions::VehicleMode::Hk;
                return dm_->demo_view()->follow_rider(mode)
                           ? "following player " +
                                 std::to_string(dm_->demo_view()->follow())
                           : "Nobody drives " + word + " now";
            }

            int id = 0;
            if (commands::CommandArgs::try_int(word, id) &&
                dm_->demo_view()->follow_player(id)) {
                return "following player " + std::to_string(id);
            }
            return "No player " + word + " in the demo";
        },
        "network demos: the player the camera follows (PageDown / PageUp in "
        "the game)");
}

std::string NetPlay::seek(const std::string& word) {
    net::NetDemoPlayer* replay = dm_->replay();
    const bool relative =
        !word.empty() && (word.front() == '+' || word.front() == '-');
    char* end = nullptr;
    const double value = std::strtod(word.c_str(), &end);
    if (end == word.c_str() || *end != '\0' || !std::isfinite(value)) {
        throw commands::CommandUsageException();
    }

    const double wanted = relative ? replay->time + value : value;
    const double at = replay->seek(wanted);
    dm_->frame(0.0f);
    clock_.over = false;
    char text[192];
    std::snprintf(text, sizeof text,
                  "demo at %.1f s (the keyframe at or before %.1f s) "
                  "of %.1f s",
                  at, wanted, replay->length());
    return std::string(text);
}

std::string NetPlay::turn_camera(const std::optional<std::string>& word) {
    net::DmDemoView::Camera& camera = dm_->demo_view()->camera;
    if (!word) {
        const int next = (static_cast<int>(camera) + 1) % 3;
        camera = static_cast<net::DmDemoView::Camera>(next);
    } else {
        std::string lower = *word;
        for (char& c : lower) {
            c = static_cast<char>(
                std::tolower(static_cast<unsigned char>(c)));
        }
        if (lower == "first") {
            camera = net::DmDemoView::Camera::FirstPerson;
        } else if (lower == "chase") {
            camera = net::DmDemoView::Camera::Chase;
        } else if (lower == "free") {
            camera = net::DmDemoView::Camera::Free;
        } else {
            throw commands::CommandUsageException();
        }
    }

    const char* name = camera == net::DmDemoView::Camera::Chase  ? "chase"
                       : camera == net::DmDemoView::Camera::Free ? "free"
                                                                 : "first";
    return "demo camera: " + std::string(name);
}

}  // namespace skynet::app
