// Port of SkyNet.Game/Net/DmDedicatedRunner.cs.

#include "net/dm_dedicated_runner.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <csignal>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <limits>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <io.h>
#include <windows.h>
#else
#include <unistd.h>
#if defined(__linux__) || defined(__ANDROID__)
#include <sys/utsname.h>
#endif
#endif

#include "retroeng/core/log.h"
#include "retroeng/core/thread_stack.h"
#include "formats/game_data.h"
#include "net/dm_dedicated.h"
#include "net/dm_protocol.h"
#include "net/dm_server.h"
#include "net/master_addresses.h"
#include "net/server_config.h"

namespace skynet::net {

namespace {

using retroeng::FileLogSink;
using retroeng::Log;
using retroeng::LogLevel;
using retroeng::TextLogSink;

std::atomic<bool> stop_requested{false};

void on_stop_signal(int) { stop_requested.store(true); }

std::string os_description() {
#if defined(_WIN32)
    return "Windows";
#elif defined(__ANDROID__)
    return "Android";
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
#elif defined(_M_IX86) || defined(__i386__)
    return "X86";
#else
    return "unknown";
#endif
}

/// C# int.TryParse (a whole number, leading sign allowed).
bool try_int(std::string_view text, int& out) {
    if (text.empty()) {
        return false;
    }
    const std::string copy(text);
    char* end = nullptr;
    errno = 0;
    const long value = std::strtol(copy.c_str(), &end, 10);
    if (errno != 0 || end == copy.c_str() || *end != '\0' ||
        value < std::numeric_limits<int>::min() ||
        value > std::numeric_limits<int>::max()) {
        return false;
    }
    out = static_cast<int>(value);
    return true;
}

/// C# double.TryParse (NumberStyles.Float, invariant).
bool try_double(std::string_view text, double& out) {
    if (text.empty()) {
        return false;
    }
    const std::string copy(text);
    char* end = nullptr;
    errno = 0;
    const double value = std::strtod(copy.c_str(), &end);
    if (end == copy.c_str() || *end != '\0' || !std::isfinite(value)) {
        return false;
    }
    out = value;
    return true;
}

std::string hex(const std::array<std::uint8_t, 32>& bytes) {
    static const char* digits = "0123456789abcdef";
    std::string text;
    text.reserve(bytes.size() * 2);
    for (const std::uint8_t byte : bytes) {
        text.push_back(digits[byte >> 4]);
        text.push_back(digits[byte & 0x0F]);
    }
    return text;
}

/// An environment variable ("" when unset).
std::string environment(const char* name) {
#if defined(_MSC_VER)
    char* value = nullptr;
    std::size_t length = 0;
    const bool found =
        _dupenv_s(&value, &length, name) == 0 && value != nullptr;
    const std::string text = found ? value : std::string();
    std::free(value);
    return text;
#else
    const char* value = std::getenv(name);
    return value != nullptr ? value : std::string();
#endif
}

std::string full_path(const std::string& path) {
    std::error_code ec;
    const std::filesystem::path absolute = std::filesystem::absolute(path, ec);
    return ec ? path : absolute.lexically_normal().string();
}

struct Options {
    std::optional<std::string> config;
    std::optional<std::string> data;
    std::optional<int> port;
    std::optional<retroeng::net::IpAddress> bind;
    double quit_after = 0.0;
    bool smoke = false;
    std::optional<std::string> password_hash;
    std::optional<std::string> master;
    std::optional<DmClassRules> classes;
};

bool parse(const std::vector<std::string>& args, Options& o,
           std::string& error) {
    for (std::size_t i = 0; i < args.size(); ++i) {
        const std::string& a = args[i];
        std::string key;
        std::string value;
        const std::size_t eq = a.find('=');
        if (eq != std::string::npos && eq > 0) {
            key = a.substr(0, eq);
            value = a.substr(eq + 1);
        } else {
            key = a;
            const bool flag =
                key == "--dedicated" || key == "--smoke" || key == "--offscreen";
            if (flag || i + 1 >= args.size() ||
                args[i + 1].rfind("--", 0) == 0) {
                value.clear();
            } else {
                value = args[++i];
            }
        }

        if (key == "--dedicated" || key == "--offscreen") {
            continue;
        }
        if (key == "--config") {
            o.config = value;
        } else if (key == "--data") {
            o.data = value;
        } else if (key == "--password-hash") {
            o.password_hash = value;
        } else if (key == "--master") {
            o.master = value;
        } else if (key == "--smoke") {
            o.smoke = true;
        } else if (key == "--classes") {
            const std::optional<DmClassRules> rules = DmProtocol::parse_rules(value);
            if (!rules) {
                error = "--classes takes dos or balanced, not '" + value + "'";
                return false;
            }
            o.classes = *rules;
        } else if (key == "--port") {
            int port = 0;
            if (!try_int(value, port) || port < 0 || port > 65535) {
                error = "--port takes a port 0-65535, not '" + value + "'";
                return false;
            }
            o.port = port;
        } else if (key == "--bind") {
            retroeng::net::IpAddress bind;
            if (!retroeng::net::IpAddress::try_parse(value, bind)) {
                error = "--bind takes an IP address, not '" + value + "'";
                return false;
            }
            o.bind = bind;
        } else if (key == "--quit-after") {
            double after = 0.0;
            if (!try_double(value, after) || after < 0.0) {
                error = "--quit-after takes seconds, not '" + value + "'";
                return false;
            }
            o.quit_after = after;
        } else {
            error = "Unknown option " + key +
                    " for a dedicated server (--config FILE, --data DIR, "
                    "--port N, --bind IP, --master HOST:PORT, --classes "
                    "dos|balanced, --quit-after S, --smoke, --password-hash "
                    "TEXT)";
            return false;
        }
    }

    if (o.smoke && o.quit_after <= 0.0) {
        o.quit_after = 60.0;
    }
    return true;
}

/// The loop's clock and the console's lines.
int loop(DmDedicated& server, const Options& o) {
    stop_requested.store(false);
    std::signal(SIGINT, on_stop_signal);
#ifdef SIGTERM
    std::signal(SIGTERM, on_stop_signal);
#endif
#ifdef SIGBREAK
    std::signal(SIGBREAK, on_stop_signal);
#endif

    // The console's lines; the reader is a background thread, as C#'s, so the
    // queue is shared and outlives this loop (the thread may block on stdin
    // until the process ends).
    struct ConsoleLines {
        std::mutex mutex;
        std::vector<std::string> lines;
    };
    const std::shared_ptr<ConsoleLines> console_lines =
        std::make_shared<ConsoleLines>();

    // stdin: a terminal or a pipe. On Windows the game is a GUI program, whose
    // parent console keeps its own keyboard; there the commands come only
    // through a redirected stdin.
    bool read_console = true;
#if defined(_WIN32)
    read_console = _isatty(_fileno(stdin)) == 0;
#endif
    if (read_console) {
        std::thread reader([console_lines] {
            retroeng::keep_crash_stack();
            char buffer[1024];
            while (std::fgets(buffer, sizeof buffer, stdin) != nullptr) {
                std::string line(buffer);
                while (!line.empty() &&
                       (line.back() == '\n' || line.back() == '\r')) {
                    line.pop_back();
                }
                std::lock_guard<std::mutex> lock(console_lines->mutex);
                console_lines->lines.push_back(std::move(line));
            }
        });
        reader.detach();
        Log::info("Server", "console: type 'help' for the commands");
    }

    const auto clock = std::chrono::steady_clock::now();
    double last = 0.0;
    for (;;) {
        const double now =
            std::chrono::duration<double>(std::chrono::steady_clock::now() -
                                          clock)
                .count();
        server.update(now - last);
        last = now;

        std::vector<std::string> due;
        {
            std::lock_guard<std::mutex> lock(console_lines->mutex);
            due.swap(console_lines->lines);
        }
        for (const std::string& line : due) {
            const std::string answer = server.execute(line);
            std::size_t begin = 0;
            while (begin < answer.size()) {
                const std::size_t end = answer.find('\n', begin);
                Log::info("Server",
                          answer.substr(begin, end == std::string::npos
                                                   ? std::string::npos
                                                   : end - begin));
                if (end == std::string::npos) {
                    break;
                }
                begin = end + 1;
            }
        }

        if (o.smoke && server.joins() >= 2 && server.rotations() >= 1 &&
            server.server().humans() == 0) {
            Log::info("Server",
                      "SMOKE dedicated: PASS (" + std::to_string(server.joins()) +
                          " joins, " +
                          std::to_string(server.rotations()) +
                          " rotation(s), " +
                          std::to_string(server.rounds()) + " round(s), " +
                          "everybody left)");
            server.stop("The smoke test is over.");
            return 0;
        }

        if (stop_requested.load()) {
            server.stop("The server is shutting down.");
            return 0;
        }

        if (server.stopped()) {
            return 0;
        }

        if (o.quit_after > 0.0 && now >= o.quit_after) {
            server.stop("The server is shutting down.");
            if (o.smoke) {
                Log::error("Server",
                           "SMOKE dedicated: FAIL (" +
                               std::to_string(server.joins()) + " joins, " +
                               std::to_string(server.rotations()) +
                               " rotation(s), " +
                               std::to_string(server.rounds()) + " round(s), " +
                               std::to_string(server.server().humans()) +
                               " still in)");
                return 1;
            }
            return 0;
        }

        std::this_thread::sleep_for(std::chrono::duration<double>(
            DmDedicatedRunner::tick_seconds));
    }
}

/// Everything after the parse: the config, the log file, the data and the
/// loop. `file` keeps the log sink alive; `served` tells the caller to log the
/// SDL state at exit.
int body(const std::vector<std::string>& args, const std::string& base_dir,
         std::unique_ptr<FileLogSink>& file, bool& served) {
    Options o;
    std::string error;
    if (!parse(args, o, error)) {
        Log::error("Server", error);
        return 2;
    }

    if (o.password_hash) {
        const std::array<std::uint8_t, 32> key =
            DmProtocol::password_key(*o.password_hash);
        std::printf("%s\n", hex(key).c_str());
        std::fflush(stdout);
        return 0;
    }

    ServerConfig config;
    if (o.config) {
        try {
            config = ServerConfig::load(*o.config);
        } catch (const std::exception& e) {
            Log::error("Server", ServerConfig::describe(*o.config, e));
            return 2;
        }
    }

    if (o.port) {
        config.port = *o.port;
    }
    if (o.bind) {
        config.bind = *o.bind;
    }
    if (o.classes) {
        config.classes = *o.classes;
    }

    std::string base = base_dir;
    if (base.empty()) {
        std::error_code ec;
        base = std::filesystem::current_path(ec).string();
    }

    // The master server: --master, server.json's, else masters.txt beside the
    // program (the repo has none).
    if (const std::optional<std::string> master = MasterAddresses::pick(
            o.master.value_or(""), config.master, base)) {
        config.master = *master;
    }

    if (!config.log_file.empty()) {
        const std::string path = config.resolve(config.log_file);
        const std::filesystem::path p(path);
        std::string folder = p.parent_path().string();
        if (folder.empty()) {
            folder = ".";
        }
        std::string name = p.stem().string();
        if (name.empty()) {
            name = "server";
        }
        std::string log_error;
        file = FileLogSink::open(folder, name, 5, &log_error);
        if (file) {
            Log::add_sink(file.get(), LogLevel::Info);
        } else {
            Log::warn("Server", "no log file (" + log_error + ")");
        }
    }

    Log::info("Server", "SkyNET dedicated server, " + os_description() + " " +
                            architecture() + ", C++17");
    Log::info("Server", "config: " +
                            (o.config ? full_path(*o.config)
                                      : std::string("none (the defaults)")));
    Log::info("Server", "SDL: " + DmDedicatedRunner::sdl_state());

    std::optional<std::string> data_dir = o.data;
    if (!data_dir) {
        const std::string env = environment("SKYNET_DATA");
        if (!env.empty()) {
            data_dir = env;
        }
    }
    const std::optional<std::string> dir = formats::GameDataLocator::locate(
        data_dir, std::nullopt,
        {base, std::filesystem::current_path().string()});
    const std::unique_ptr<formats::GameData> data =
        dir ? formats::GameData::open(*dir) : nullptr;
    if (!data) {
        Log::error("Server",
                   "No game data found: pass --data <dir> or set SKYNET_DATA.");
        return 2;
    }

    std::string start_error;
    const std::unique_ptr<DmDedicated> server =
        DmDedicated::start(*data, config, &start_error);
    if (!server) {
        Log::error("Server",
                   start_error.empty() ? "the server did not start"
                                       : start_error);
        return 1;
    }

    served = true;
    return loop(*server, o);
}

}  // namespace

bool DmDedicatedRunner::wants(const std::vector<std::string>& args) {
    for (const std::string& a : args) {
        if (a == "--dedicated" || a.rfind("--password-hash", 0) == 0) {
            return true;
        }
    }
    return false;
}

int DmDedicatedRunner::run(const std::vector<std::string>& args,
                           const std::string& base_dir) {
    TextLogSink::attach_parent_console();
    TextLogSink console(/*plain=*/true);
    Log::add_sink(&console, LogLevel::Info);

    std::unique_ptr<FileLogSink> file;
    bool served = false;
    int code = 1;
    try {
        code = body(args, base_dir, file, served);
    } catch (const std::exception& e) {
        Log::error("Server", std::string("dedicated server: ") + e.what());
        code = 1;
    }

    if (served) {
        Log::info("Server", "SDL at exit: " + sdl_state());
    }

    Log::remove_sink(&console);
    if (file) {
        Log::remove_sink(file.get());
        file.reset();
    }
    return code;
}

std::string DmDedicatedRunner::sdl_state() {
#if defined(_WIN32)
    const HMODULE sdl = GetModuleHandleA("SDL3.dll");
    if (sdl == nullptr) {
        return "native SDL3 library not loaded (no window, GPU or audio)";
    }
    char path[MAX_PATH] = {};
    const DWORD length = GetModuleFileNameA(sdl, path, MAX_PATH);
    return "native SDL3 LOADED (" +
           std::string(path, length < MAX_PATH ? length : MAX_PATH) + ")";
#elif defined(__linux__) || defined(__ANDROID__)
    std::FILE* maps = std::fopen("/proc/self/maps", "rb");
    if (maps == nullptr) {
        return "unknown (no /proc/self/maps)";
    }
    std::string text;
    char buffer[4096];
    std::size_t got = 0;
    while ((got = std::fread(buffer, 1, sizeof buffer, maps)) != 0) {
        text.append(buffer, got);
        if (text.size() > 4u * 1024u * 1024u) {
            break;
        }
    }
    std::fclose(maps);
    const std::size_t at = text.find("libSDL3");
    if (at == std::string::npos) {
        return "native SDL3 library not loaded (no window, GPU or audio)";
    }
    const std::size_t from = text.rfind('\n', at);
    const std::size_t to = text.find('\n', at);
    const std::string line = text.substr(
        from == std::string::npos ? 0 : from + 1,
        (to == std::string::npos ? text.size() : to) -
            (from == std::string::npos ? 0 : from + 1));
    // The maps line's fields: the library is its last path.
    const std::size_t slash = line.rfind('/');
    return "native SDL3 LOADED (" +
           (slash == std::string::npos ? line : line.substr(slash)) + ")";
#else
    return "unknown (this platform)";
#endif
}

}  // namespace skynet::net
