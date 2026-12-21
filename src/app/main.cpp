// SkyNET.App's entry point (Program.cs, GameMain.cs): the command line, the
// log's sinks and the tools that run before any window, then the game itself.
//
// The window, the renderer, the sound, the game's context and the loop are
// AppHost (src/app/app_host.cpp), which hands each frame to the mode of the
// moment (TitleMode, PlayMode). This file stays the thin part: parse, set up
// logging, dispatch a headless tool or a dedicated server, else run the app.
//
// The command line is skynet::app::Options (a port of SkyNet.App/Options.cs):
// run `skynet-sdl --help` for it. --hidden is a port shorthand for
// --offscreen, and --shot for --screenshot.

#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
// windows.h's legacy DOS-era keywords would rewrite the engine's names.
#undef near
#undef far
#undef small
// The HUD's message box class: windows.h maps MessageBox to its API's.
#undef MessageBox
#endif

#if defined(__ANDROID__)
// SDL's activity calls SDL_main from libmain.so: this renames main() to it.
#include <SDL3/SDL_main.h>
#include <SDL3/SDL_system.h>

#include <fstream>

#include "app/android_setup.h"
#include "retroeng/platform/logcat_sink.h"
#endif

#include "retroeng/core/job_system.h"
#include "retroeng/core/log.h"
#include "retroeng/core/log_header.h"
#include "retroeng/platform/crash_report.h"
#include "retroeng/platform/sdl_log.h"
#include "retroeng/platform/system_dialog.h"
#include "retroeng/platform/window.h"
#include "app/app_host.h"
#include "app/app_tools.h"
#include "app/options.h"
#include "formats/game_data.h"
#include "render/enhanced/irradiance_files.h"
#include "settings/menu_settings.h"
#include "net/dm_dedicated_runner.h"
#include "net/dm_headless.h"
#include "storage/cache_version.h"
#include "storage/data_dialogs.h"
#include "storage/data_root.h"
#include "storage/user_folder.h"

namespace {

using retroeng::platform::CrashBox;
using retroeng::platform::CrashReport;
using skynet::app::AppHost;
using skynet::app::Options;

/// The folder the game runs from (AppContext.BaseDirectory); the mods folder
/// sits beside it.
std::filesystem::path executable_folder() {
#if defined(__ANDROID__)
    // No writable folder beside the .so: the user folder, the app's external
    // files folder (Android/data/<package>/files) or the SkyNET folder played
    // in place (DataSetup), keeps the mods, logs and settings.
    return std::filesystem::u8path(skynet::storage::user_folder());
#elif defined(_WIN32)
    std::wstring buffer(MAX_PATH, L'\0');
    for (;;) {
        const DWORD length = GetModuleFileNameW(
            nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
        if (length == 0) {
            break;
        }
        if (length < buffer.size()) {
            buffer.resize(length);
            return std::filesystem::path(buffer).parent_path();
        }
        buffer.resize(buffer.size() * 2);
    }
#elif defined(__linux__)
    std::error_code link_error;
    const std::filesystem::path self =
        std::filesystem::read_symlink("/proc/self/exe", link_error);
    if (!link_error && !self.empty()) {
        return self.parent_path();
    }
#endif
    std::error_code error;
    const std::filesystem::path current = std::filesystem::current_path(error);
    return error ? std::filesystem::path() : current;
}

std::optional<std::string> environment(const char* name) {
#ifdef _MSC_VER
    char* value = nullptr;
    std::size_t length = 0;
    if (_dupenv_s(&value, &length, name) == 0 && value != nullptr) {
        std::string result(value);
        std::free(value);
        return result;
    }
    return std::nullopt;
#else
    if (const char* value = std::getenv(name)) {
        return std::string(value);
    }
    return std::nullopt;
#endif
}

#if defined(__ANDROID__)
/// Logcat is readable by the phone's tools: no storage paths in it.
constexpr bool on_phone = true;
/// Logcat's tag for the game's log.
constexpr const char* logcat_tag = "SkyNET";
/// The desktop's command line for a run on the phone (a demo to profile, a
/// map), one argument a line, in the app's own external folder: only adb and
/// the user reach it. Never the SkyNET folder played in place, which other
/// apps with All files access can write (--master, --play-script...).
constexpr const char* extra_args_file = "args.txt";

/// The setup's folders as the command line (C#'s GameActivity.SdlMain):
/// --data, --mods-dir, --log-dir, then args.txt. False when the user quit
/// the setup. A run given --data (adb) skips it.
bool android_args(std::vector<std::string>& args) {
    for (const std::string& arg : args) {
        if (arg == "--data") {
            return true;
        }
    }

    const std::optional<skynet::app::GameFiles> files =
        skynet::app::android_files();
    if (!files) {
        return false;
    }

    const std::string& root = files->user_root;
    skynet::storage::set_user_folder(root);
    std::vector<std::string> given = {
        "--data", files->data_dir,
        "--mods-dir", skynet::app::DataSetup::mods_of(root),
        "--log-dir", skynet::app::DataSetup::logs_of(root)};
    const char* own = SDL_GetAndroidExternalStoragePath();
    std::ifstream extra;
    if (own) {
        extra.open(std::filesystem::u8path(own) / extra_args_file);
    }
    for (std::string line; std::getline(extra, line);) {
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) {
            line.pop_back();
        }
        if (!line.empty()) {
            given.push_back(line);
        }
    }
    given.insert(given.end(), args.begin(), args.end());
    args = std::move(given);
    return true;
}
#endif

#if !defined(__ANDROID__)
constexpr bool on_phone = false;
#endif

/// The port's shorthands, rewritten to the options' own names: --hidden is
/// --offscreen and --shot is --screenshot.
std::vector<std::string> game_arguments(
    const std::vector<std::string>& args) {
    std::vector<std::string> translated;
    translated.reserve(args.size());
    for (const std::string& arg : args) {
        if (arg == "--hidden") {
            translated.emplace_back("--offscreen");
        } else if (arg == "--shot") {
            translated.emplace_back("--screenshot");
        } else {
            translated.push_back(arg);
        }
    }
    return translated;
}

/// The tools' data folder (storage::DataRoot): --data, else SKYNET_DATA, else
/// the usual places beside the program and the current folder, else the
/// SkyNET folder the game was given before. Never asks. Null when none holds
/// data.
std::unique_ptr<skynet::formats::GameData> open_data(const Options& options) {
    skynet::storage::DataLookup lookup;
    lookup.command = options.data;
    lookup.environment = environment("SKYNET_DATA");
    lookup.base_dirs = {executable_folder().u8string(),
                        std::filesystem::current_path().u8string()};
    const std::string remembered =
        skynet::settings::SettingsStore::load(
            skynet::settings::SettingsStore::default_path())
            .data_root;
    if (!remembered.empty()) {
        lookup.remembered = remembered;
    }

    skynet::storage::SystemDataDialogs dialogs("SkyNET");
    const skynet::storage::DataFound found =
        skynet::storage::DataRoot::find(lookup, dialogs);
    return found.data_dir.empty()
               ? nullptr
               : skynet::formats::GameData::open(found.data_dir);
}

std::string mods_folder(const Options& options) {
    return options.mods_dir.value_or((executable_folder() / "mods").u8string());
}

/// The log's sinks for one run (AppTools.StartLog): the tools print to the
/// console alone; the game writes the ring, the console on request and the log
/// file, then closes them at the end.
class Sinks {
public:
    ~Sinks() {
        for (auto it = sinks_.rbegin(); it != sinks_.rend(); ++it) {
            retroeng::Log::remove_sink(*it);
        }
    }

    void add(retroeng::LogSink* sink) {
        retroeng::Log::add_sink(sink);
        sinks_.push_back(sink);
    }

private:
    std::vector<retroeng::LogSink*> sinks_;
};

/// The headless tools GameMain.Run dispatches before it makes a window (the
/// --gen-* tools wait for their mods). Returns the process's exit code.
int run_tool(const Options& options, skynet::formats::GameData& data) {
    if (options.bake) {
        return skynet::app::AppTools::bake_all(data, mods_folder(options),
                                               options.rebake);
    }
    // G6: the ENHANCED look's light bake.
    if (options.bake_irradiance) {
        return skynet::app::AppTools::bake_irradiance(
            data, mods_folder(options), *options.bake_irradiance);
    }
    if (options.gen_hires) {
        return skynet::app::AppTools::gen_hires(
            data, *options.gen_hires,
            skynet::storage::cache_folder(), options.banks);
    }
    if (options.gen_relief) {
        return skynet::app::AppTools::gen_relief(data, *options.gen_relief);
    }
    if (options.gen_materials) {
        return skynet::app::AppTools::gen_materials(data,
                                                    *options.gen_materials);
    }
    if (options.walk_test) {
        return skynet::app::AppTools::walk_test(data, options,
                                                *options.walk_test);
    }
    if (options.music_wav) {
        return skynet::app::AppTools::music_wav(data, options,
                                                options.music_wav->path,
                                                options.music_wav->seconds);
    }
    if (options.fire_test) {
        return skynet::app::AppTools::fire_test(data, options);
    }
    if (options.play_script && !options.screenshot) {
        return skynet::app::AppTools::play_headless(
            data, *options.play_script,
            options.difficulty.value_or(
                skynet::enemies::DifficultyLevel::Medium));
    }
    return 0;
}

/// The game itself: the window, the data, the sound and the loop (AppHost).
/// The log's ring is the developer console's scrollback. `net_run`: --host /
/// --join, the deathmatch the window starts (AppHost.cs's netRun).
int run(const Options& options, retroeng::LogRing& ring,
        std::optional<skynet::net::DmRunOptions> net_run) {
    AppHost host(options, ring, std::move(net_run));
    return host.run();
}

}  // namespace

int main(int argc, char** argv) {
    std::vector<std::string> args;
    args.reserve(static_cast<std::size_t>(argc > 0 ? argc - 1 : 0));
    for (int i = 1; i < argc; ++i) {
        args.emplace_back(argv[i]);
    }

#if defined(__ANDROID__)
    // Logcat from the first line: a start-up failure shows there. Then the
    // game's files: a fresh install asks for them (DataSetup).
    const std::unique_ptr<retroeng::platform::LogcatSink> logcat =
        retroeng::platform::LogcatSink::for_android(logcat_tag);
    Sinks early;
    early.add(logcat.get());
    if (!android_args(args)) {
        return 0;
    }
#endif

    // --help: the options into the cmd window the game was started from, else
    // a message box (started from Explorer, a GUI exe has no console).
    for (const std::string& arg : args) {
        if (arg == "--help" || arg == "-h" || arg == "-?" || arg == "/?") {
            if (retroeng::TextLogSink::attach_parent_console()) {
                std::printf("%s\n", Options::help());
            } else {
                retroeng::platform::SystemDialog::info("SkyNET", Options::help());
            }
            return 0;
        }
    }

    // A dedicated server (--dedicated --config server.json): no window, no
    // GPU, no sound.
    if (skynet::net::DmDedicatedRunner::wants(args)) {
        return skynet::net::DmDedicatedRunner::run(
            args, executable_folder().u8string());
    }

    // A network deathmatch (--host / --join): headless with --smoke or
    // --headless; otherwise the game's window, which waits for AppHost.
    std::vector<std::string> game_args = args;
    std::optional<skynet::net::DmRunOptions> net_run;
    std::string net_error;
    if (skynet::net::DmHeadless::wants(args)) {
        if (skynet::net::DmHeadless::headless(args)) {
            return skynet::net::DmHeadless::run(args);
        }
        const skynet::net::DmHeadless::Split split =
            skynet::net::DmHeadless::split(args);
        net_run = skynet::net::DmHeadless::parse(split.net, net_error);
        game_args = split.game;
    }

    std::string error;
    const std::optional<Options> options =
        Options::parse(game_arguments(game_args), error);
    if (!options) {
        // A GUI exe: the error goes into the caller's console.
        retroeng::TextLogSink::attach_parent_console();
        std::fprintf(stderr, "%s\n", error.c_str());
        std::fprintf(stderr, "Run with --help for the options.\n");
        return 2;
    }
    if (!net_error.empty()) {
        retroeng::TextLogSink::attach_parent_console();
        std::fprintf(stderr, "%s\n", net_error.c_str());
        return 2;
    }

    const bool tool = skynet::app::AppTools::is_tool(*options);
    const bool interactive = skynet::app::AppTools::is_interactive(*options);

    // The log's sinks: the tools print to the console alone; the game writes
    // the ring, the console on request and the log file (AppTools.StartLog).
    retroeng::LogRing ring(500);
    retroeng::TextLogSink console_sink(true);
    // Declared before the sinks so it outlives them: the Sinks destructor
    // removes (and flushes) every sink it added, the file last.
    std::unique_ptr<retroeng::FileLogSink> log_file;
    Sinks sinks;
    if (tool) {
        // A GUI-subsystem exe has no console: a tool run from cmd prints into
        // the caller's.
        retroeng::TextLogSink::attach_parent_console();
        sinks.add(&console_sink);
    } else {
        sinks.add(&ring);
        // The game writes its log to the file and the in-game console; stdout
        // only on request.
        if (options->console_log &&
            retroeng::TextLogSink::attach_parent_console()) {
            sinks.add(&console_sink);
        }
        // logs/ beside the game; where that cannot be written (Program
        // Files), the app-data folder.
        std::string log_error;
        log_file = retroeng::FileLogSink::open(
            options->log_dir.value_or((executable_folder() / "logs").u8string()),
            "skynet", 5, &log_error);
        const bool fallback = log_file == nullptr;
        const bool chosen = options->log_dir.has_value();
        if (!log_file) {
            log_file = retroeng::FileLogSink::open(
                skynet::settings::SettingsStore::log_folder(), "skynet", 5,
                &log_error);
        }
        if (log_file) {
            sinks.add(log_file.get());
        }
        // The file starts with the program, the OS and the command line
        // (LogHeader.Write in StartLog).
        retroeng::LogHeader::write("SkyNET", SKYNET_FULL_VERSION, args,
                                   {"--data"});
        // Which SDL3 runs; the engine's ends in "(RetroEng fixes 1)".
        retroeng::Log::info(retroeng::LogHeader::category,
                            "SDL " + retroeng::platform::Window::sdl_version());
        if (log_file) {
            retroeng::Log::info(
                "App", fallback
                           ? "Log: the game's folder cannot be written, so this "
                             "log is in the app-data folder"
                           : chosen && on_phone ? std::string("Log: logs/ in the user folder")
                           : chosen ? "Log: " + *options->log_dir
                                    : "Log: logs/skynet.log beside the game");
        } else {
            retroeng::Log::info("App", "Log: no log file (" + log_error + ")");
        }
    }

    // The crash handlers (GameMain.Run): an exception nothing catches, on any
    // thread, and a native crash (SDL, the driver). A hidden window (--offscreen)
    // has nobody to close a message box, so it is not shown there.
    const bool box = interactive && !tool && !options->offscreen;
    CrashReport::install({"SkyNET", log_file ? log_file->path() : std::string(),
                          box ? CrashBox::Shown : CrashBox::Hidden, &ring});
    // SDL's own errors (and SDL_GPU's debug layer under --gpu-debug) into the log.
    retroeng::platform::SdlLog::install(options->gpu_debug);

    // The job pool's size, before anything uses it: --workers, else the
    // settings' "workers", else the engine's pick. It cannot change while the
    // game runs (the console's workers saves it for the next start).
    {
        const skynet::settings::MenuSettings stored =
            skynet::settings::SettingsStore::load(
                skynet::settings::SettingsStore::default_path());
        std::optional<int> workers = options->workers;
        const bool from_settings = !workers && stored.workers >= 0;
        if (from_settings) {
            workers = stored.workers;
        }
        retroeng::JobSystem::configure(workers.value_or(-1));
        if (!tool) {
            const unsigned cores = std::thread::hardware_concurrency();
            retroeng::Log::info(
                "App",
                "Job pool: " +
                    std::to_string(retroeng::JobSystem::shared().workers()) +
                    " workers (" +
                    (options->workers ? "--workers"
                                      : from_settings ? "settings" : "auto") +
                    ", " + std::to_string(cores) + " cores)");
        }
    }

    // Another build's cache goes before anything reads it.
    skynet::storage::CacheVersion::refresh(skynet::storage::cache_folder(),
                                           SKYNET_FULL_VERSION);

    // G6: older builds' light bakes beside the game: the cache holds them now.
    skynet::enhanced::IrradianceFiles::remove_legacy(
        skynet::storage::user_folder());

    const bool tools = tool || options->bake || options->gen_hires ||
                       options->gen_relief || options->gen_materials;
    int code = 1;
    try {
        if (tools) {
            std::unique_ptr<skynet::formats::GameData> data =
                open_data(*options);
            if (!data) {
                code = skynet::app::AppTools::fatal(
                    "No game data found: pass --data <dir> or set SKYNET_DATA "
                    "to the folder holding MDMDMAP2.BSA.",
                    skynet::app::AppTools::can_ask(*options) && !tool);
            } else {
                code = run_tool(*options, *data);
            }
        } else {
            code = run(*options, ring, std::move(net_run));
        }
    } catch (const std::exception& failure) {
        CrashReport::report("main loop", CrashReport::describe(failure));
        code = tools ? 1 : CrashReport::exit_code;
    } catch (...) {
        CrashReport::report("main loop", "a non-standard exception");
        code = tools ? 1 : CrashReport::exit_code;
    }

    retroeng::Log::flush(true);
    return code;
}
