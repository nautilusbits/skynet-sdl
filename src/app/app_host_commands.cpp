// The console (AppHost.Commands.cs): the app's own commands on the game, the
// menus, the saves and the sound; the view's are app_host_view_commands.cpp.

#include "app/app_host.h"

#include <cctype>
#include <cstdio>
#include <unordered_map>
#include <vector>

#include "retroeng/core/command_registry.h"
#include "retroeng/core/job_system.h"
#include "retroeng/render/gpu_backend.h"

#include "app/game_context.h"
#include "audio/music_player.h"
#include "gameplay/campaign/game_session.h"
#include "gameplay/campaign/save_game.h"
#include "gameplay/enemies/difficulty.h"
#include "gameplay/enemies/robot_ai.h"
#include "ui/hud/dos_hud.h"

namespace skynet::app {

namespace {

namespace commands = retroeng::commands;

}  // namespace

void AppHost::register_app_commands() {
    register_game_commands();
    register_workers_command();
    register_save_commands();
    register_rule_commands();
    register_view_commands();
    register_music_command();
    register_text_commands();
    stereo_.register_commands(*commands_);
    demos_.register_commands(*commands_);
    net_.register_commands(*commands_);
    register_stats_command();
}

void AppHost::register_game_commands() {
    commands_->add(
        "version", "version",
        [this](const commands::CommandArgs&) {
            const retroeng::render::GpuInfo& gpu = renderer_->gpu();
            return std::string("SkyNET C++ port " SKYNET_VERSION "; ") +
                   (data_->game() == formats::GameKind::SkyNet
                        ? "SkyNet"
                        : "Terminator: Future Shock") +
                   " data; " +
                   retroeng::render::gpu_backends::name(gpu.backend) + " on " +
                   gpu.device;
        },
        "the build, the data and the GPU");

    commands_->add(
        "quit", "quit",
        [this](const commands::CommandArgs&) {
            quit_ = true;
            return std::string();
        },
        "leaves the game", {"exit"});

    // The automap from the console (AppHost.Commands.cs's `automap`): a
    // campaign map being played, as Tab would.
    commands_->add(
        "automap", "automap",
        [this](const commands::CommandArgs&) {
            return std::string(open_automap()
                                   ? "Automap"
                                   : "No automap here (a campaign map being "
                                     "played)");
        },
        "the automap (key Tab, pad R3): arrows turn and tilt, + and - zoom, "
        "Esc or Tab close; clearautomap forgets it");
}

void AppHost::register_workers_command() {
    commands_->add(
        "workers", "workers [N|auto]",
        [this](const commands::CommandArgs& args) {
            return workers_line(args.optional_word(0));
        },
        "the job pool's worker threads (auto: cores - 1, 2..8); takes effect "
        "at the next start",
        {"jobs"});
}

std::string AppHost::workers_line(const std::optional<std::string>& asked) {
    const int running = retroeng::JobSystem::shared().workers();
    if (!asked) {
        const std::string saved =
            settings_.workers < 0
                ? "auto (" +
                      std::to_string(
                          retroeng::JobSystem::default_worker_count()) +
                      ")"
                : std::to_string(settings_.workers);
        return std::to_string(running) +
               " job workers running; settings: " + saved;
    }
    const std::string& word = *asked;
    int value = 0;
    if (word == "auto" || word == "AUTO" || word == "Auto") {
        value = settings::MenuSettings::auto_workers;
    } else if (!commands::CommandArgs::try_int(word, value) ||
               value > retroeng::JobSystem::max_workers) {
        return "workers: 0.." +
               std::to_string(retroeng::JobSystem::max_workers) +
               " or auto";
    }
    // The pool cannot resize while jobs run: the settings take it, the
    // next start uses it.
    settings_.workers = value;
    if (!options_.offscreen) {
        settings::MenuSettings stored =
            settings::SettingsStore::load(settings_path_);
        stored.workers = value;
        settings::SettingsStore::save(stored, settings_path_);
    }
    const int wanted =
        value < 0 ? retroeng::JobSystem::default_worker_count() : value;
    return wanted == running
               ? std::to_string(running) + " job workers (as running)"
               : std::to_string(wanted) + " job workers from the next "
                                           "start (" +
                     std::to_string(running) + " now)";
}

void AppHost::register_save_commands() {
    commands_->add(
        "menu", "menu",
        [this](const commands::CommandArgs&) {
            quit_to_title();
            return std::string("Title");
        },
        "back to the title");

    commands_->add(
        "save",
        "save [1-" + std::to_string(campaign::SaveSlots::count) + "]",
        [this](const commands::CommandArgs& args) {
            const int slot =
                args.optional_int(0, 1, campaign::SaveSlots::count)
                    .value_or(campaign::SaveSlots::quick_slot + 1) -
                1;
            return save_game(slot) ? "Saved to slot " + std::to_string(slot + 1)
                                   : std::string("Cannot save now");
        },
        "saves (no slot: the F6 slot)");

    commands_->add(
        "load",
        "load [1-" + std::to_string(campaign::SaveSlots::count) + "]",
        [this](const commands::CommandArgs& args) {
            const int slot =
                args.optional_int(0, 1, campaign::SaveSlots::count)
                    .value_or(campaign::SaveSlots::quick_slot + 1) -
                1;
            if (!context_->slots().label(slot)) {
                return "Slot " + std::to_string(slot + 1) + " is empty";
            }
            load_game(slot);
            return "Loaded slot " + std::to_string(slot + 1);
        },
        "loads (no slot: the F7 slot)");
}

void AppHost::register_rule_commands() {
    commands_->add(
        "difficulty", "difficulty <low|med|high>",
        [this](const commands::CommandArgs& args) {
            settings_.difficulty = args.choice(
                0, std::unordered_map<std::string, enemies::DifficultyLevel>{
                       {"low", enemies::DifficultyLevel::Low},
                       {"med", enemies::DifficultyLevel::Medium},
                       {"medium", enemies::DifficultyLevel::Medium},
                       {"high", enemies::DifficultyLevel::High}});
            apply_settings(settings_);
            const char* names[] = {"low", "med", "high", "high"};
            return std::string("difficulty ") +
                   names[static_cast<int>(settings_.difficulty)] +
                   " (this run)";
        },
        "the robots' fire rate and the damage both ways");

    commands_->add(
        "robotai", "robotai [classic|improved]",
        [this](const commands::CommandArgs& args) {
            if (args.is_empty()) {
                return std::string("robotai ") +
                       std::string(enemies::robot_ai_word(
                           settings_.robot_ai));
            }
            settings_.robot_ai = args.choice(
                0, std::unordered_map<
                       std::string, enemies::RobotAi>{
                       {"classic", enemies::RobotAi::Classic},
                       {"improved", enemies::RobotAi::Improved}});
            apply_settings(settings_);
            if (!options_.offscreen) {
                // Kept in the settings file; the rest of the file as it is on
                // disk.
                settings::MenuSettings stored =
                    settings::SettingsStore::load(settings_path_);
                stored.robot_ai = settings_.robot_ai;
                settings::SettingsStore::save(stored, settings_path_);
            }
            return std::string("robotai ") +
                   std::string(enemies::robot_ai_word(
                       settings_.robot_ai));
        },
        "ROBOT AI: classic (DOS's robots) or improved (round obstacles, "
        "memory, no shots into walls)");
}

void AppHost::register_music_command() {
    commands_->add(
        "music", "music [off | title | <song> | 0-100]",
        [this](const commands::CommandArgs& args) {
            audio::MusicPlayer* music = context_->music();
            if (music == nullptr) {
                return std::string("No music (--no-music)");
            }
            const std::optional<std::string> word = args.optional_word(0);
            if (!word) {
                char text[128];
                std::snprintf(
                    text, sizeof text, "music %s, volume %.0f %%",
                    music->current() ? music->current()->c_str() : "off",
                    static_cast<double>(music->volume() /
                                        audio::MusicPlayer::default_volume *
                                        100.0f));
                return std::string(text);
            }
            std::string lower = *word;
            for (char& c : lower) {
                c = static_cast<char>(
                    std::tolower(static_cast<unsigned char>(c)));
            }
            if (lower == "off" || lower == "stop") {
                music->stop();
                return std::string("music off");
            }
            if (lower == "title") {
                music->play_title();
                return "music " + music->current().value_or("off");
            }
            int number = 0;
            if (commands::CommandArgs::try_int(*word, number)) {
                const int percent = args.int_value(0, 0, 100);
                music->set_volume(audio::MusicPlayer::default_volume *
                                  percent / 100.0f);
                return "music volume " + std::to_string(percent) +
                       " % (this run)";
            }
            return play_song(*word);
        },
        "the score: a song (T200, TITLE.HMI...), the title's, off, or the "
        "volume");
}

std::string AppHost::play_song(std::string song) {
    for (char& c : song) {
        c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    }
    if (song.find('.') == std::string::npos) {
        song += ".HMI";
    }
    if (!data_->read_loose(song)) {
        return "No " + song + " in the data";
    }
    context_->music()->play(song);
    return "music " + song;
}

void AppHost::register_text_commands() {
    commands_->add(
        "hint", "hint <text>",
        [this](const commands::CommandArgs& args) {
            const std::string text = args.rest();
            if (text.empty()) {
                throw commands::CommandUsageException();
            }
            hud().show_hint(text);
            return std::string();
        },
        "a line in the panel's message window");

    commands_->add(
        "status", "status <text>",
        [this](const commands::CommandArgs& args) {
            const std::string text = args.rest();
            if (text.empty()) {
                throw commands::CommandUsageException();
            }
            hud().show_status(text);
            return std::string();
        },
        "a status line over the view");

    commands_->add(
        "screenshot", "screenshot <file.bmp>",
        [this](const commands::CommandArgs& args) {
            const std::string path = args.rest();
            if (path.empty()) {
                throw commands::CommandUsageException();
            }
            pending_shot_ = path;
            return "Screenshot after this frame: " + path;
        },
        "saves the next frame");
}

void AppHost::register_stats_command() {
    commands_->add(
        "stats", "stats",
        [this](const commands::CommandArgs&) {
            const double recent = frame_times_.recent_mean();
            int alive = 0;
            if (const enemies::Robots* robots = session().robots()) {
                for (const std::unique_ptr<enemies::Enemy>& robot :
                     robots->all()) {
                    if (robot->alive()) {
                        ++alive;
                    }
                }
            }
            const retroeng::render::RenderStats stats = renderer_->stats();
            const retroeng::render::RenderMemory memory = renderer_->memory();
            char text[320];
            std::snprintf(text, sizeof text,
                          "%d draw calls, %d triangles, %.2f ms a frame (last "
                          "60); %d robots alive; window %d x %d; GPU %lld MB "
                          "textures + %lld MB meshes (DETAIL %s)",
                          stats.draw_calls, stats.triangles,
                          recent * 1000.0, alive, window_.width(),
                          window_.height(),
                          static_cast<long long>(memory.texture_bytes >> 20),
                          static_cast<long long>(memory.mesh_bytes >> 20),
                          settings_.detail == Detail::Low
                              ? "LOW"
                              : settings_.detail == Detail::Medium ? "MED"
                                                                  : "HIGH");
            return std::string(text);
        },
        "what the last frames cost, and the GPU memory held");
}

}  // namespace skynet::app
