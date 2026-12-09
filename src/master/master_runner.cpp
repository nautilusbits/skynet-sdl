#include "master/master_runner.h"

#include <atomic>
#include <chrono>
#include <cmath>
#include <csignal>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <memory>
#include <optional>
#include <thread>

#if defined(__linux__)
#include <sys/utsname.h>
#endif

#include "retroeng/core/log.h"
#include "retroeng/net/master/master_server.h"
#include "master/master_console.h"
#include "master/master_options.h"
#include "master/master_settings.h"
#include "master/stdin_lines.h"

namespace skynet::master {

namespace {

using retroeng::FileLogSink;
using retroeng::Log;
using retroeng::LogLevel;
using retroeng::net::master::MasterConfig;
using retroeng::net::master::MasterServer;

constexpr const char* category = "Master";
constexpr const char* default_log_name = "master";
/// Runs of the log file kept (this one and four before).
constexpr int log_runs_kept = 5;
constexpr auto poll_pause = std::chrono::milliseconds(10);

std::atomic<bool> stop_requested{false};

void on_stop_signal(int) { stop_requested.store(true); }

void catch_stop_signals() {
    stop_requested.store(false);
    std::signal(SIGINT, on_stop_signal);
    std::signal(SIGTERM, on_stop_signal);
#ifdef SIGBREAK
    std::signal(SIGBREAK, on_stop_signal);
#endif
}

std::string os_description() {
#if defined(_WIN32)
    return "Windows";
#elif defined(__linux__)
    utsname name{};
    if (uname(&name) == 0) {
        return std::string(name.sysname) + " " + name.release;
    }
    return "Linux";
#elif defined(__APPLE__)
    return "macOS";
#else
    return "unknown OS";
#endif
}

std::string architecture() {
#if defined(_M_X64) || defined(__x86_64__)
    return "X64";
#elif defined(_M_ARM64) || defined(__aarch64__)
    return "Arm64";
#else
    return "unknown";
#endif
}

std::string whole(double value) {
    return std::to_string(std::llround(value));
}

/// The log file beside the config: logs/master.log -> logs/master.log, the
/// runs before as master.1.log ...
std::unique_ptr<FileLogSink> open_log(const std::string& path) {
    const std::filesystem::path p = std::filesystem::u8path(path);
    std::string folder = p.parent_path().u8string();
    if (folder.empty()) {
        folder = ".";
    }
    std::string name = p.stem().u8string();
    if (name.empty()) {
        name = default_log_name;
    }

    std::string why;
    std::unique_ptr<FileLogSink> file =
        FileLogSink::open(folder, name, log_runs_kept, &why);
    if (!file) {
        Log::warn(category, "no log file (" + why + ")");
    }
    return file;
}

/// listening on port 27900, direct check from port 51234; heartbeat 60 s, ...
std::string listening_line(const MasterServer& master,
                           const MasterConfig& config) {
    std::string games = "any";
    if (!config.games.empty()) {
        games.clear();
        for (const std::string& game : config.games) {
            games += (games.empty() ? "" : ", ") + game;
        }
    }

    const std::string bind =
        config.bind ? " (" + config.bind->text() + ")" : std::string();
    return "listening on port " + std::to_string(master.port()) + bind +
           ", direct check from port " + std::to_string(master.probe_port()) +
           "; heartbeat " + whole(config.heartbeat_seconds) +
           " s, entries go after " + whole(config.entry_ttl_seconds()) +
           " s, games " + games;
}

/// Polls the master until quit, a signal or --quit-after.
ExitCode loop(MasterServer& master, double quit_after) {
    catch_stop_signals();
    StdinLines console;
    const auto start = std::chrono::steady_clock::now();
    while (!stop_requested.load()) {
        const double now = std::chrono::duration<double>(
                               std::chrono::steady_clock::now() - start)
                               .count();
        master.poll(now);

        for (const std::string& line : console.take()) {
            const ConsoleAnswer answer = MasterConsole::answer(master, line, now);
            for (const std::string& text : answer.lines) {
                Log::info(category, text);
            }
            if (answer.action == ConsoleAction::Stop) {
                stop_requested.store(true);
            }
        }

        if (quit_after > 0.0 && now >= quit_after) {
            break;
        }
        std::this_thread::sleep_for(poll_pause);
    }

    Log::info(category, "stopping");
    return ExitCode::Stopped;
}

/// Everything after the sinks; `file` keeps the log file's sink alive.
ExitCode body(const std::vector<std::string>& args, const std::string& version,
              std::unique_ptr<FileLogSink>& file) {
    MasterOptions o;
    std::string error;
    const OptionsVerdict verdict = MasterOptions::parse(args, o, error);
    if (verdict == OptionsVerdict::Help) {
        std::printf("%s\n", MasterOptions::usage);
        std::fflush(stdout);
        return ExitCode::Stopped;
    }
    if (verdict == OptionsVerdict::Bad) {
        Log::error(category, error);
        return ExitCode::BadSetup;
    }

    // master.json (the defaults without one), then the command line over it.
    MasterFile settings;
    if (o.config) {
        try {
            settings = MasterSettings::load(*o.config);
        } catch (const std::exception& e) {
            Log::error(category, *o.config + ": " + e.what());
            return ExitCode::BadSetup;
        }
    }
    MasterConfig& config = settings.config;
    config.port = o.port.value_or(config.port);
    if (o.bind) {
        config.bind = o.bind;
    }

    if (!settings.log_file.empty()) {
        file = open_log(settings.log_file);
        if (file) {
            Log::add_sink(file.get(), LogLevel::Info);
        }
    }

    Log::info(category, "SkyNET master server " + version + ", " +
                            os_description() + " " + architecture() +
                            ", C++17");
    std::string start_error;
    const std::unique_ptr<MasterServer> master =
        MasterServer::start(config, start_error);
    if (!master) {
        Log::error(category,
                   start_error.empty() ? "did not start" : start_error);
        return ExitCode::NoPort;
    }

    master->log = [](const std::string& line) { Log::info(category, line); };
    Log::info(category, listening_line(*master, config));
    const ExitCode code = loop(*master, o.quit_after);
    master->dispose();
    return code;
}

}  // namespace

ExitCode MasterRunner::run(const std::vector<std::string>& args,
                           const std::string& version) {
    retroeng::TextLogSink console(/*plain=*/false);
    Log::add_sink(&console, LogLevel::Info);

    std::unique_ptr<FileLogSink> file;
    ExitCode code = ExitCode::NoPort;
    try {
        code = body(args, version, file);
    } catch (const std::exception& e) {
        Log::error(category, e.what());
    }

    Log::remove_sink(&console);
    if (file) {
        Log::remove_sink(file.get());
    }
    return code;
}

}  // namespace skynet::master
