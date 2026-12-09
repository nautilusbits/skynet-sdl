#include "app/campaign_demos.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <exception>
#include <utility>

#include "retroeng/core/command_registry.h"
#include "retroeng/core/demo_file.h"
#include "retroeng/core/file_io.h"
#include "retroeng/core/log.h"
#include "retroeng/core/net_demo.h"

#include "app/app_paths.h"
#include "app/demo_clock.h"
#include "app/net_play.h"
#include "app/options.h"
#include "app/play_host.h"
#include "assets/missions/mission_table.h"
#include "gameplay/campaign/game_session.h"
#include "gameplay/campaign/save_game.h"
#include "gameplay/demos/campaign_demo.h"
#include "gameplay/demos/demo_runner.h"
#include "gameplay/enemies/difficulty.h"
#include "gameplay/weapons/inventory.h"
#include "gameplay/weapons/weapon_system.h"
#include "net/dm_game.h"
#include "settings/menu_settings.h"
#include "ui/hud/dos_hud.h"
#include "ui/menu/menu_system.h"

namespace skynet::app {

namespace {

namespace commands = retroeng::commands;
using campaign::GameSession;
using demos::CampaignDemo;
using demos::CampaignPlayback;
using demos::CampaignRecorder;
using retroeng::Log;

}  // namespace

CampaignDemos::CampaignDemos(PlayHost& host, NetPlay& net, DemoClock& clock,
                             const Options& options,
                             const settings::MenuSettings& settings)
    : host_(host),
      net_(net),
      clock_(clock),
      options_(options),
      settings_(settings) {}

CampaignDemos::~CampaignDemos() = default;

bool CampaignDemos::holds() const noexcept {
    return clock_.paused && playback_ != nullptr;
}

std::optional<std::string> CampaignDemos::start_recording(
    const std::string& name, std::optional<int> mission,
    std::optional<int> side) {
    stop(std::nullopt);

    std::optional<campaign::SaveGame> save;
    if (!mission) {
        if (!host_.session().can_save()) {
            return std::string(
                "Cannot record from here (record <name> mission <n> starts a "
                "mission)");
        }
        save = host_.session().capture();
    }

    // A fresh session of the running game, so a recording and its playback
    // start alike. The port has one game's context; Begin puts the demo's
    // start (its save, or its mission and kit) on the session.
    host_.session().set_robot_ai(settings_.robot_ai);
    host_.session().full_pickups = settings_.full_pickups;
    retroeng::DemoData demo = CampaignDemo::create(
        host_.session(), host_.controls(), settings_.difficulty,
        mods_folder(options_), host_.has_blocks());
    if (save) {
        CampaignDemo::set_save_start(demo, *save);
    } else {
        host_.session().weapons().inventory().reset();
        CampaignDemo::set_mission_start(demo, host_.session(), *mission, side);
    }

    recording_ = std::make_unique<CampaignRecorder>(
        std::move(demo), CampaignDemo::path_of(name));
    try {
        CampaignDemo::begin(host_.session(), recording_->demo());
    } catch (const std::exception& error) {
        recording_.reset();
        return std::string("The demo's start does not load (") +
               error.what() + ")";
    }
    if (host_.session().map_file() == nullptr) {
        recording_.reset();
        return std::string("The demo's map did not start");
    }

    host_.enter_mode(RunMode::campaign);
    host_.resume_game();
    const retroeng::DemoData& started = recording_->demo();
    Log::info("Demo", "Recording " + recording_->path() + ": " +
                          started.field(CampaignDemo::key_start).value_or("") +
                          " start, mission " +
                          started.field(CampaignDemo::key_mission).value_or("") +
                          ", MAP." +
                          started.field(CampaignDemo::key_map).value_or(""));
    return std::nullopt;
}

std::optional<std::string> CampaignDemos::record_net(const std::string& name) {
    return net_.start_recording(CampaignDemo::path_of(name));
}

std::optional<std::string> CampaignDemos::start_playback(
    const std::string& name, Pace pace) {
    if (net_.game() != nullptr && !net_.replaying()) {
        return std::string("No demos in a network game");
    }

    stop(std::nullopt);
    const std::string path = CampaignDemo::path_of(name);

    // A network demo records the wire (docs/demos.md "Network demos"): a
    // client on its recorded messages, no server and no simulation.
    if (retroeng::NetDemoFile::is_net_demo(path)) {
        if (options_.rehash) {
            return name + ": a network demo has no checks to rehash";
        }
        std::optional<std::string> why = net_.start_replay(name, path);
        if (!why && pace == Pace::timed) {
            net_.time_replay();
        }
        return why;
    }

    retroeng::DemoData demo;
    try {
        demo = retroeng::DemoFile::read(path);
    } catch (const std::exception& error) {
        return name + ": " + error.what();
    }

    std::vector<std::string> warnings;
    if (const std::optional<std::string> why = CampaignDemo::refusal(
            demo, host_.data(), mods_folder(options_), host_.has_blocks(),
            warnings)) {
        return name + ": " + *why;
    }
    for (const std::string& warning : warnings) {
        Log::warn("Demo", name + ": " + warning + " (a desync may follow)");
    }

    try {
        CampaignDemo::begin(host_.session(), demo);
    } catch (const std::exception& error) {
        return name + ": the start does not load (" +
               std::string(error.what()) + ")";
    }

    host_.menu().close();
    demos::DemoChecks checks = demos::DemoChecks::Each;
    if (options_.rehash) {
        checks = demos::DemoChecks::Rehash;
    } else if (options_.benchmark) {
        checks = demos::DemoChecks::Off;
    }
    playback_ = std::make_unique<CampaignPlayback>(
        std::move(demo), host_.controls(), checks);
    clock_.name = name;
    path_ = path;
    clock_.paused = false;
    if (pace == Pace::timed && host_.loop() != nullptr) {
        start_timing();
    }

    apply_clock();
    host_.enter_mode(RunMode::campaign);
    host_.resume_game();
    const retroeng::DemoData& played = playback_->demo();
    char ticks[64];
    std::snprintf(ticks, sizeof ticks, "%d ticks (%.1f s)",
                  played.ticks(),
                  played.ticks() /
                      static_cast<double>(GameSession::ticks_per_second));
    Log::info("Demo", "Playing " + path + ": " + ticks + ", " +
                          played.field(CampaignDemo::key_start).value_or("") +
                          " start, mission " +
                          played.field(CampaignDemo::key_mission).value_or("") +
                          ", MAP." +
                          played.field(CampaignDemo::key_map).value_or("") +
                          (pace == Pace::timed ? ", timed" : ""));
    return std::nullopt;
}

void CampaignDemos::apply_clock() {
    if (host_.loop() == nullptr) {
        return;
    }
    const double scale = playback_ ? clock_.speed : 1.0;
    host_.loop()->set_time_scale(scale);
    host_.loop()->set_max_steps_per_frame(
        std::max(8, static_cast<int>(std::ceil(8 * scale))));
}

void CampaignDemos::start_timing() {
    host_.loop()->set_one_tick_per_frame(true);
    host_.use_vsync(retroeng::render::VSync::Off);
    timedemo_start_ = std::chrono::steady_clock::now();
    timedemo_presented_ = host_.presented_frames();
}

void CampaignDemos::loop_started() {
    if (!playback_) {
        return;
    }

    apply_clock();
    if (clock_.quits) {
        start_timing();
    }
}

bool CampaignDemos::before_playback_tick(retroeng::TickInput& tick) {
    if (!playback_) {
        return true;
    }

    if (playback_->done()) {
        finish_playback();
        return false;
    }
    tick = playback_->before_tick([this](const std::string& text) {
        CampaignDemo::apply(host_.session(), text, host_.commands());
    });
    return true;
}

void CampaignDemos::after_playback_tick() {
    if (!playback_) {
        return;
    }

    if (const retroeng::DemoDesync* desync =
            playback_->after_tick(host_.session())) {
        Log::warn("Demo", clock_.name + ": " + desync->to_string());
        host_.hud().show_status("DEMO DESYNC AFTER TICK " +
                                std::to_string(desync->tick));
    }
}

void CampaignDemos::before_recorded_tick() {
    if (!recording_) {
        return;
    }

    GameSession& game = host_.session();
    recording_->before_tick(
        demos::HeadlessCampaign::level_of(game.difficulty()), game.robot_ai(),
        game.full_pickups);
}

void CampaignDemos::after_recorded_tick(const retroeng::TickInput& tick) {
    if (recording_) {
        recording_->after_tick(host_.session(), tick);
    }
}

void CampaignDemos::record_command(const commands::Command& command,
                                   const std::vector<std::string>& words) {
    if (recording_) {
        recording_->command(command, words);
    }
}

void CampaignDemos::finish_playback() {
    if (!playback_) {
        return;
    }

    const retroeng::DemoCursor& cursor = playback_->cursor();
    const retroeng::DemoDesync* desync = playback_->desync();
    std::string line =
        clock_.name + ": " + std::to_string(cursor.tick) + " ticks, ";
    if (desync != nullptr) {
        line += desync->to_string();
    } else if (playback_->checks() == demos::DemoChecks::Off) {
        line += "checks off (--benchmark)";
    } else if (playback_->checks() == demos::DemoChecks::Rehash) {
        line += rehash();
    } else {
        line += std::to_string(cursor.checked) + " checks, no desync";
    }
    if (host_.loop() != nullptr && host_.loop()->one_tick_per_frame()) {
        const double seconds = std::chrono::duration<double>(
                                   std::chrono::steady_clock::now() -
                                   timedemo_start_)
                                   .count();
        // Frames presented, not caught: split mode's build may drop some.
        const int frames = host_.presented_frames() - timedemo_presented_;
        char rate[96];
        std::snprintf(rate, sizeof rate,
                      "; timedemo %d frames in %.2f s = %.1f fps (%.0f "
                      "ticks/s)",
                      frames, seconds, frames / std::max(seconds, 1e-6),
                      cursor.tick / std::max(seconds, 1e-6));
        line += rate;
    }

    Log::info("Demo", line);
    host_.hud().show_status(desync != nullptr ? "DEMO DESYNC" : "DEMO OVER");
    stop(std::nullopt);
    if (clock_.quits) {
        host_.quit();
        return;
    }

    // As in Quake: a demo that played to its end goes back to the title, not
    // a frozen map.
    host_.quit_to_title();
}

std::string CampaignDemos::rehash() {
    // The played file stays as .old; the new one has the same name, so
    // --playdemo NAME plays the rehashed demo.
    try {
        const retroeng::DemoData demo = playback_->rehashed();
        const std::string old = CampaignDemo::keep_old(path_);
        try {
            retroeng::DemoFile::write(path_, demo);
        } catch (const std::exception&) {
            // Not written: the played file goes back under its name.
            retroeng::move_file_overwrite(old, path_);
            throw;
        }
        return std::to_string(demo.checks()) + " checks rehashed to " +
               path_ + " (was kept as " + old + ")";
    } catch (const std::exception& error) {
        Log::error("Demo", clock_.name + ": not rehashed: " + error.what());
        return std::string("not rehashed: ") + error.what();
    }
}

std::optional<std::string> CampaignDemos::stop(
    const std::optional<std::string>& why) {
    const bool timed_net = clock_.timed;
    std::optional<std::string> said = net_.stop_demo(why);
    if (timed_net && !clock_.timed) {
        restore_vsync();
    }
    if (const std::optional<std::string> recorded = stop_recording(why)) {
        said = recorded;
    }
    if (const std::optional<std::string> played = stop_playback(why)) {
        said = played;
    }
    return said;
}

void CampaignDemos::restore_vsync() {
    host_.use_vsync(options_.no_vsync ? retroeng::render::VSync::Off
                                      : settings_.vsync);
}

std::optional<std::string> CampaignDemos::stop_recording(
    const std::optional<std::string>& why) {
    if (!recording_) {
        return std::nullopt;
    }

    std::optional<std::string> said;
    std::unique_ptr<CampaignRecorder> recorder = std::move(recording_);
    recording_.reset();
    try {
        const std::string path = recorder->save();
        said = "Recorded " + std::to_string(recorder->ticks()) +
               " ticks to " + path;
        Log::info("Demo",
                  *said + (why ? " (" + *why + ")" : std::string()));
    } catch (const std::exception& error) {
        said = "The demo was not written: " + std::string(error.what());
        Log::error("Demo", *said);
    }
    return said;
}

std::optional<std::string> CampaignDemos::stop_playback(
    const std::optional<std::string>& why) {
    if (!playback_) {
        return std::nullopt;
    }

    std::optional<std::string> said;
    const int ticks = playback_->cursor().tick;
    const int total = playback_->demo().ticks();
    said = clock_.name + ": stopped after " + std::to_string(ticks) +
           " of " + std::to_string(total) + " ticks";
    if (const retroeng::DemoDesync* desync = playback_->desync()) {
        said->append(", ");
        said->append(desync->to_string());
    }
    if (why) {
        Log::info("Demo", *said + " (" + *why + ")");
    }

    playback_.reset();
    clock_.paused = false;
    if (host_.loop() != nullptr) {
        host_.loop()->set_one_tick_per_frame(false);
    }
    restore_vsync();
    host_.session().set_difficulty(
        enemies::Difficulty::of(settings_.difficulty));
    host_.session().full_pickups = settings_.full_pickups;
    apply_clock();
    return said;
}

void CampaignDemos::register_commands(commands::CommandRegistry& commands) {
    register_recording(commands);
    register_playback(commands);
}

void CampaignDemos::register_recording(commands::CommandRegistry& commands) {
    commands.add(
        "record", "record <name> [mission <n> | map <n>]",
        [this](const commands::CommandArgs& args) { return record(args); },
        "records a demo to demos/<name>.sndemo: from here (a save of the game "
        "now), or from a mission's start; in a network game, what the server "
        "sends");

    commands.add(
        "stop", "stop",
        [this](const commands::CommandArgs&) {
            if (const std::optional<std::string> said =
                    stop(std::string("stop"))) {
                return *said;
            }
            return std::string("No demo is recording or playing");
        },
        "ends the recording (writes it) or the playback");
}

std::string CampaignDemos::record(const commands::CommandArgs& args) {
    const std::string name = args.word(0);
    std::optional<std::string> kind = args.optional_word(1);
    if (kind) {
        for (char& c : *kind) {
            c = static_cast<char>(
                std::tolower(static_cast<unsigned char>(c)));
        }
    }
    if (!kind) {
        // A live network game records what the server sends, not the
        // campaign's demo.
        if (net_.game() != nullptr && !net_.replaying()) {
            if (const std::optional<std::string> why =
                    record_net(name)) {
                return *why;
            }
            return "Recording the network game to " + name +
                   " (stop ends it; leaving the game too)";
        }
        if (const std::optional<std::string> why =
                start_recording(name, std::nullopt, std::nullopt)) {
            return *why;
        }
        return "Recording " + name + " from here (stop ends it)";
    }
    const int n = args.int_value(2, 0, 999);
    int number = 0;
    std::optional<int> side;
    if (*kind == "mission") {
        number = n;
    } else if (*kind == "map") {
        if (const std::optional<missions::Mission> mission =
                host_.session().table().for_map(n)) {
            number = mission->number;
            if (mission->start_map != n) {
                side = n;
            }
        } else {
            number = 0;
            side = n;
        }
    } else {
        throw commands::CommandUsageException();
    }
    if (const std::optional<std::string> why =
            start_recording(name, number, side)) {
        return *why;
    }
    return "Recording " + name + " from the start of " +
           (number > 0 ? "mission " + std::to_string(number)
                       : "MAP." + std::to_string(n)) +
           " (stop ends it)";
}

void CampaignDemos::register_playback(commands::CommandRegistry& commands) {
    commands.add(
        "playdemo", "playdemo <name>",
        [this](const commands::CommandArgs& args) {
            const std::string name = args.word(0);
            if (const std::optional<std::string> why =
                    start_playback(name, Pace::real_time)) {
                return *why;
            }
            return "Playing " + name;
        },
        "plays a demo back (Esc pauses, demospeed, demopause; stop ends it)");

    commands.add(
        "timedemo", "timedemo <name>",
        [this](const commands::CommandArgs& args) {
            const std::string name = args.word(0);
            if (const std::optional<std::string> why =
                    start_playback(name, Pace::timed)) {
                return *why;
            }
            return "Timing " + name;
        },
        "plays a demo as fast as the frames render and reports the frame "
        "rate");

    commands.add(
        "demospeed", "demospeed [0.25-8]",
        [this](const commands::CommandArgs& args) {
            clock_.speed = args.optional_float(0, 0.25f, 8.0f).value_or(1.0f);
            apply_clock();
            char text[64];
            std::snprintf(text, sizeof text, "demo speed x%g",
                          clock_.speed);
            return std::string(text);
        },
        "the playback's speed (no argument: x1)");

    commands.add(
        "demopause", "demopause",
        [this](const commands::CommandArgs&) {
            const bool playing = playback_ != nullptr ||
                                 net_.replaying();
            clock_.paused = playing && !clock_.paused;
            return std::string(clock_.paused
                                   ? "demo paused"
                                   : playing ? "demo playing"
                                             : "No demo is playing");
        },
        "holds or resumes the playback");
}

}  // namespace skynet::app
