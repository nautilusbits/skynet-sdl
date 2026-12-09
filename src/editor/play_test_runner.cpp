#include "editor/play_test_runner.h"

#include <algorithm>
#include <cctype>
#include <exception>
#include <filesystem>
#include <optional>
#include <string>
#include <system_error>
#include <vector>

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
// windef.h spells these empty; the engine's headers use them as names.
#undef near
#undef far
#endif

#include "retroeng/core/log.h"
#include "retroeng/core/math.h"
#include "retroeng/core/world_definition.h"
#include "assets/missions/mission_file.h"
#include "assets/mods/mod_content.h"
#include "editor/editor_camera.h"
#include "editor/editor_options.h"
#include "editor/editor_session.h"
#include "editor/game_process.h"
#include "editor/level_terrain.h"
#include "editor/play_test.h"
#include "editor/save_slot.h"
#include "editor/shown_level.h"
#include "ui/devtools/editor_link.h"

namespace skynet::editor {

namespace {

/// The folder the editor's executable runs from (AppContext.BaseDirectory).
/// TODO(port): the engine has no public equivalent; app_host.cpp, main.cpp and
/// editor_prefs.cpp each keep a private copy of this helper.
std::string executable_folder() {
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
            return std::filesystem::path(buffer).parent_path().u8string();
        }
        buffer.resize(buffer.size() * 2);
    }
#elif defined(__linux__)
    std::error_code link_error;
    const std::filesystem::path self =
        std::filesystem::read_symlink("/proc/self/exe", link_error);
    if (!link_error && !self.empty()) {
        return self.parent_path().u8string();
    }
#endif
    std::error_code error;
    const std::filesystem::path current = std::filesystem::current_path(error);
    return error ? std::string() : current.u8string();
}

/// Whether two names are the same, ignoring case (C#'s OrdinalIgnoreCase).
bool same_name(const std::string& a, const std::string& b) {
    return a.size() == b.size() &&
           std::equal(a.begin(), a.end(), b.begin(), [](char x, char y) {
               return std::tolower(static_cast<unsigned char>(x)) ==
                      std::tolower(static_cast<unsigned char>(y));
           });
}

}  // namespace

PlayTestRunner::PlayTestRunner(const EditorOptions& options,
                               EditorSession& session, ShownLevel& shown,
                               EditorCamera& camera, SaveSlot& save_slot,
                               LevelTerrain& terrain)
    : options_(options),
      session_(session),
      shown_(shown),
      camera_(camera),
      save_slot_(save_slot),
      terrain_(terrain) {}

PlayTestRunner::~PlayTestRunner() = default;

bool PlayTestRunner::running() {
    return game_ != nullptr && game_->running();
}

bool PlayTestRunner::start(bool from_camera) {
    if (session_.doc() == nullptr || session_.doc()->mission() == nullptr ||
        !shown_.instance()) {
        retroeng::Log::warn("Play-test", "Open a mission's level first");
        return false;
    }
    const retroeng::WorldInstance* instance =
        session_.doc()->mission()->world().instance(*shown_.instance());
    if (instance == nullptr) {
        retroeng::Log::warn("Play-test", "Open a mission's level first");
        return false;
    }

    const std::string folder = executable_folder();
    const std::filesystem::path exe =
        std::filesystem::u8path(folder) / PlayTest::game_exe();
    std::error_code exists_error;
    if (!running() && !std::filesystem::exists(exe, exists_error)) {
        retroeng::Log::error("Play-test", std::string(PlayTest::game_exe()) +
                                              " is not beside the editor (" +
                                              folder +
                                              "): it cannot play-test");
        return false;
    }

    try {
        PlayTest::write(*session_.doc(), save_slot_.mods_dir());
        terrain_.write_copies(PlayTest::folder(save_slot_.mods_dir()));
    } catch (const std::exception& e) {
        retroeng::Log::error("Play-test",
                             PlayTest::folder(save_slot_.mods_dir()) +
                                 " cannot be written: " + e.what());
        return false;
    }

    if (!link_) {
        link_ = std::make_unique<devtools::EditorLinkHost>();
    }
    frame();
    if (running() && link_->send_reload()) {
        retroeng::Log::info("Play-test",
                            "Edits written: the game reloads its map");
        return true;
    }

    if (running()) {
        // Started but not linked yet (or no longer): the old window goes, a new
        // one starts.
        stop_game();
    }

    std::vector<std::string> user_mods;
    for (const std::string& mod : mods::ModContent::enabled()) {
        bool system = false;
        for (const std::string& name : save_slot_.system_mods()) {
            if (same_name(mod, name)) {
                system = true;
                break;
            }
        }
        if (!system) {
            user_mods.push_back(mod);
        }
    }

    const int map = missions::MissionFile::layer_map(*instance);
    std::vector<std::string> args = PlayTest::arguments(
        std::optional<std::string>(session_.data()->dir()),
        save_slot_.mods_dir(), user_mods, map, link_->port(),
        from_camera ? std::optional<retroeng::Vec3>(camera_.eye) : std::nullopt,
        from_camera ? std::optional<float>(camera_.yaw * 180.0f /
                                           3.14159265358979323846f)
                    : std::nullopt);
    if (options_.offscreen) {
        args.emplace_back("--offscreen");
    }

    game_ = GameProcess::start(exe.u8string(), args, folder);
    if (!game_) {
        retroeng::Log::error(
            "Play-test", std::string(PlayTest::game_exe()) + " does not start");
        return false;
    }

    std::string line = PlayTest::game_exe();
    for (const std::string& arg : args) {
        line += ' ';
        line += arg;
    }
    retroeng::Log::info("Play-test", line);
    return true;
}

void PlayTestRunner::frame() {
    if (!link_) {
        return;
    }
    for (const std::string& line : link_->poll()) {
        retroeng::Log::info("Play-test", "Game: " + line);
    }
}

void PlayTestRunner::end() {
    stop_game();
    link_.reset();
    // PlayTest::remove() swallows a folder it cannot remove (the C# warns).
    PlayTest::remove(save_slot_.mods_dir());
}

void PlayTestRunner::stop_game() {
    if (game_) {
        game_->stop();
        game_.reset();
    }
}

}  // namespace skynet::editor
