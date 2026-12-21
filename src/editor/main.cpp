// SkyNet.Edit's entry point (Program.cs): the command line, the log's sinks,
// the data set and its mods, then the editor's window (EditorApp).
//
// The editor is a program of its own beside the game: the game's exe carries no
// ImGui. It opens one mission's world as the game loads it, in the ORIGINAL or
// ENHANCED look, with a fly camera and the panels; --check-missions and
// --cycle-missions run it offscreen and fail on an error the log counted.
//
// The command line is skynet::editor::EditorOptions (a port of Program.cs's
// record): run `skynetedit --help` for it.

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
// windows.h's legacy DOS-era keywords would rewrite the engine's names.
#undef near
#undef far
#undef small
#endif

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

#include "retroeng/core/log.h"
#include "retroeng/platform/sdl_log.h"
#include "retroeng/platform/splash_window.h"
#include "retroeng/platform/system_dialog.h"
#include "retroeng/platform/window.h"
#include "retroeng/core/mod_order.h"
#include "editor/editor_app.h"
#include "editor/editor_options.h"
#include "editor/gltf_export.h"
#include "editor/editor_prefs.h"
#include "editor/editor_session.h"
#include "editor/splash_screen.h"
#include "formats/game_data.h"
#include "settings/menu_settings.h"
#include "storage/cache_version.h"
#include "storage/data_dialogs.h"
#include "storage/data_root.h"
#include "storage/user_folder.h"
#include "world/baking/block_store.h"
#include "ui/menu/title_art.h"
#include "assets/mods/mod_content.h"

namespace {

using skynet::editor::EditorApp;
using skynet::editor::EditorOptions;
using skynet::editor::EditorPrefs;

/// The folder the editor runs from (AppContext.BaseDirectory): the preferences
/// and the default mods folder sit beside it.
std::filesystem::path executable_folder() {
#if defined(_WIN32)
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

/// Counts the errors logged (--check-missions fails on any), as Program.cs's
/// ErrorCount sink does.
class ErrorCount final : public retroeng::LogSink {
public:
    /// Off the log before its members go (LogSink's rule).
    ~ErrorCount() override { retroeng::Log::remove_sink(this); }

    void write(const retroeng::LogEntry& entry) override {
        if (entry.level >= retroeng::LogLevel::Error) {
            ++count_;
        }
    }

    int count() const { return count_.load(); }

private:
    std::atomic<int> count_{0};
};

/// The log's sinks for one run: added here, removed at the end (the ring, the
/// console on request and the file). A borrowed sink must be declared before
/// the Sinks so it outlives them; the file is owned here, removed before it
/// dies.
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

    void own(std::unique_ptr<retroeng::LogSink> sink) {
        add(sink.get());
        owned_.push_back(std::move(sink));
    }

private:
    std::vector<retroeng::LogSink*> sinks_;
    std::vector<std::unique_ptr<retroeng::LogSink>> owned_;
};

/// The other game's data beside `data` (Program.cs's EditorApp.OtherData): the
/// SkyNET folder a Future Shock folder knows, or the installer's Future Shock
/// folder beside SkyNET's. Null when it is not there.
std::unique_ptr<skynet::formats::GameData> other_data(
    skynet::formats::GameData& data) {
    using skynet::formats::GameDataLocator;
    std::optional<std::string> dir;
    if (data.game() == skynet::formats::GameKind::FutureShock) {
        dir = data.sky_net_dir();
    } else {
        dir = GameDataLocator::other_game_dir(data.dir());
    }
    if (!dir) {
        return nullptr;
    }
    std::unique_ptr<skynet::formats::GameData> other =
        skynet::formats::GameData::open(*dir, data.sky_net_dir());
    return other && other->game() != data.game() ? std::move(other) : nullptr;
}

/// A person sees the editor and can answer a dialog: no hidden window, no
/// batch, capture, script or export run.
bool can_ask(const EditorOptions& options) {
    return !options.offscreen && !options.export_gltf &&
           options.splash_request() != skynet::editor::SplashRequest::Automated;
}

/// The data folder: --data, else the preferences' Data folder, else
/// SKYNET_DATA, gamedata beside the editor, the SkyNET folder picked before
/// (the game's settings), else the player picks it. A pick goes into the
/// game's settings, the rest of the file as on disk.
skynet::storage::DataFound find_data(const EditorOptions& options,
                                     const EditorPrefs& prefs) {
    using skynet::settings::MenuSettings;
    using skynet::settings::SettingsStore;
    namespace storage = skynet::storage;

    storage::DataLookup lookup;
    lookup.command = options.data ? options.data : prefs.data_dir;
    lookup.environment = environment("SKYNET_DATA");
    lookup.base_dirs = {executable_folder().u8string(),
                        std::filesystem::current_path().u8string()};
    const std::string settings_path = SettingsStore::default_path();
    const std::string remembered = SettingsStore::load(settings_path).data_root;
    if (!remembered.empty()) {
        lookup.remembered = remembered;
    }
    lookup.ask = !can_ask(options)     ? storage::DataAsk::Never
                 : options.pick_data   ? storage::DataAsk::Always
                                       : storage::DataAsk::IfMissing;

    storage::SystemDataDialogs dialogs("SkyNetEdit");
    const storage::DataFound found = storage::DataRoot::find(lookup, dialogs);
    if (found.source == storage::DataSource::Picked) {
        MenuSettings stored = SettingsStore::load(settings_path);
        stored.data_root = found.root;
        SettingsStore::save(stored, settings_path);
        retroeng::Log::info("Edit", "SkyNET folder picked: " + found.root);
    }
    return found;
}

}  // namespace

int main(int argc, char** argv) {
    std::vector<std::string> args;
    args.reserve(static_cast<std::size_t>(argc > 0 ? argc - 1 : 0));
    for (int i = 1; i < argc; ++i) {
        args.emplace_back(argv[i]);
    }

    for (const std::string& arg : args) {
        if (arg == "--help" || arg == "-h" || arg == "-?" || arg == "/?") {
            if (retroeng::TextLogSink::attach_parent_console()) {
                std::printf("%s\n", EditorOptions::help().c_str());
            } else {
                retroeng::platform::SystemDialog::info("SkyNetEdit",
                                                       EditorOptions::help());
            }
            return 0;
        }
    }

    std::string error;
    const std::optional<EditorOptions> parsed = EditorOptions::parse(args, error);
    if (!parsed) {
        retroeng::TextLogSink::attach_parent_console();
        std::fprintf(stderr, "%s\n", error.c_str());
        std::fprintf(stderr, "Run with --help for the arguments.\n");
        return 2;
    }
    const EditorOptions options = *parsed;
    const bool batch =
        options.check_missions || options.check_ids ||
        options.cycle_missions.has_value();

    // The log's sinks: the ring the panels read, the console on request and the
    // log file beside the editor.
    retroeng::LogRing ring(2000);
    retroeng::TextLogSink console(true);
    ErrorCount errors;
    Sinks sinks;
    sinks.add(&ring);
    sinks.add(&errors);
    if (options.console_log || options.check_missions ||
        options.export_gltf.has_value()) {
        retroeng::TextLogSink::attach_parent_console();
        sinks.add(&console);
    }
    std::string log_error;
    std::unique_ptr<retroeng::FileLogSink> log_file = retroeng::FileLogSink::open(
        (executable_folder() / "logs").u8string(), "skynetedit", 5, &log_error);
    if (log_file) {
        sinks.own(std::move(log_file));
    }

    int code = 2;
    try {
        retroeng::platform::SdlLog::install(false);
        // Which SDL3 runs; the engine's ends in "(RetroEng fixes 1)".
        retroeng::Log::info("Start",
                            "SDL " + retroeng::platform::Window::sdl_version());

        // The preferences (SkyNetEdit.json beside the settings, or --prefs);
        // the command line overrides them. --check-missions and
        // --cycle-missions read them but never write them.
        if (!options.prefs) {
            EditorPrefs::move_beside_settings();
        }
        const std::string prefs_path =
            options.prefs.value_or(EditorPrefs::default_path());
        EditorPrefs prefs = EditorPrefs::load(prefs_path);
        // An offscreen run without its own --prefs borrows the user's file: it
        // neither takes the settings nor writes them, only the folders, mods and
        // panels to start with.
        const bool borrowed = options.offscreen && !options.prefs;
        if (borrowed) {
            prefs = prefs.reset();
            prefs.place = std::nullopt;
        }

        // The game's lookup (storage::DataRoot), the preferences' Data folder
        // as a given one; the SkyNET folder picked is the game's too.
        const skynet::storage::DataFound found = find_data(options, prefs);
        if (found.source == skynet::storage::DataSource::Cancelled) {
            retroeng::Log::info("Edit", "No SkyNET folder picked: quitting");
            return 0;
        }
        // Another build's cache goes before anything reads it.
        skynet::storage::CacheVersion::refresh(
            skynet::storage::cache_folder(), SKYNET_FULL_VERSION);

        std::unique_ptr<skynet::formats::GameData> data =
            found.data_dir.empty()
                ? nullptr
                : skynet::formats::GameData::open(found.data_dir);
        if (!data) {
            const std::string problem =
                found.problem.empty() ? "No game data found in " + found.data_dir
                                      : found.problem;
            retroeng::Log::error("Edit", problem);
            if (can_ask(options)) {
                retroeng::platform::SystemDialog::error("SkyNetEdit", problem);
            }
            return 2;
        }

        // --game: the other data set when the folder found is the other game's.
        if (options.game && *options.game != data->game()) {
            std::unique_ptr<skynet::formats::GameData> other = other_data(*data);
            if (!other || other->game() != *options.game) {
                retroeng::Log::error(
                    "Edit", std::string("--game ") +
                                (*options.game ==
                                         skynet::formats::GameKind::FutureShock
                                     ? "shock"
                                     : "skynet") +
                                ": that game's data is not beside " + data->dir());
                return 2;
            }
            data = std::move(other);
        }

        const std::vector<std::string> system_mods{
            skynet::baking::BlockStore::system_mod_name(
                skynet::formats::GameKind::SkyNet),
            skynet::baking::BlockStore::system_mod_name(
                skynet::formats::GameKind::FutureShock)};
        const std::filesystem::path mods_folder = std::filesystem::absolute(
            options.mods_dir
                ? std::filesystem::u8path(*options.mods_dir)
                : prefs.mods_dir
                      ? std::filesystem::u8path(*prefs.mods_dir)
                      : executable_folder() / "mods");
        const std::string mods_dir = mods_folder.u8string();
        std::optional<std::vector<std::string>> command_mods;
        if (options.mod) {
            command_mods = retroeng::ModOrder::parse(*options.mod);
        }
        const std::vector<std::string> mods =
            retroeng::ModOrder::effective(prefs.mods, command_mods,
                                                    system_mods);
        if (!mods.empty()) {
            skynet::mods::ModContent::mount(mods_dir, mods);
        }

        // --export-gltf: models to .glb files (after the mods: their robot
        // table hangs the segments), no window.
        if (options.export_gltf) {
            return skynet::editor::GltfExport::run(
                *data, *options.export_gltf,
                options.export_dir.value_or(
                    skynet::editor::GltfExport::default_dir));
        }

        // The splash: its own small window from here until the editor's
        // first frame (nothing offscreen). Declared before the app, so it
        // outlives the app's SplashScreen that closes it.
        using skynet::editor::SplashScreen;
        const bool splash_shows =
            SplashScreen::shows(options.splash_request(), prefs);
        const std::optional<retroeng::platform::SplashImage> art =
            splash_shows ? skynet::menu::TitleArt::splash(*data)
                         : std::nullopt;
        std::unique_ptr<retroeng::platform::SplashWindow> splash_window;
        std::unique_ptr<SplashScreen> splash;
        if (splash_shows) {
            splash_window = std::make_unique<retroeng::platform::SplashWindow>(
                art, SplashScreen::title, SplashScreen::version(data->game()));
            retroeng::platform::SplashWindow* const window = splash_window.get();
            splash = std::make_unique<SplashScreen>(
                [window](const std::string& status) {
                    window->set_status(status);
                },
                [window, &art, shot = options.splash_shot] {
                    if (shot) {
                        SplashScreen::save_shot(*shot, art);
                    }
                    window->close();
                });
            splash->step(SplashScreen::data);
        }

        // The editor owns the blocks (a game switch replaces them). An
        // offscreen batch or a borrowed file does not write the preferences.
        using skynet::editor::EditorSession;
        EditorApp app(options, *data,
                      EditorSession::open_blocks(mods_dir, *data), ring, prefs,
                      (batch || borrowed)
                          ? std::nullopt
                          : std::optional<std::string>(prefs_path),
                      mods_dir, system_mods, std::move(splash));
        code = options.check_missions
                   ? app.check_missions()
                   : options.check_ids
                         ? app.check_ids()
                         : options.cycle_missions
                               ? app.cycle_missions(*options.cycle_missions)
                               : app.run();
        if (batch) {
            retroeng::Log::info(
                "Edit",
                errors.count() == 0
                    ? "Every mission opened without errors"
                    : std::to_string(errors.count()) + " error(s) logged");
            code = code == 0 && errors.count() == 0 ? 0 : 1;
        }
    } catch (const std::exception& failure) {
        retroeng::Log::error("Edit", std::string("Unhandled: ") + failure.what());
        code = 1;
    } catch (...) {
        retroeng::Log::error("Edit", "Unhandled: a non-standard exception");
        code = 1;
    }

    retroeng::Log::flush(true);
    return code;
}
