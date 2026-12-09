#include "app/app_paths.h"

#include <cstdlib>
#include <optional>
#include <string>
#include <system_error>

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

#include "app/app_tools.h"
#include "app/options.h"
#include "storage/data_dialogs.h"
#include "storage/user_folder.h"

namespace skynet::app {

namespace {

constexpr const char* data_dialog_title = "SkyNET";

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

}  // namespace

std::filesystem::path executable_folder() {
#if defined(__ANDROID__)
    // The user folder: the app's external files folder, or the SkyNET folder
    // played in place; the game's mods, caches and logs live there.
    return std::filesystem::u8path(storage::user_folder());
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

storage::DataFound find_data(const Options& options,
                             const std::string& remembered) {
    storage::DataLookup lookup;
    lookup.command = options.data;
    lookup.environment = environment("SKYNET_DATA");
    lookup.base_dirs = {executable_folder().u8string(),
                        std::filesystem::current_path().u8string()};
    if (!remembered.empty()) {
        lookup.remembered = remembered;
    }

    // Offscreen, scripted and tool runs never wait on a dialog.
    lookup.ask = !AppTools::can_ask(options) ? storage::DataAsk::Never
                 : options.pick_data         ? storage::DataAsk::Always
                                             : storage::DataAsk::IfMissing;

    storage::SystemDataDialogs dialogs(data_dialog_title);
    return storage::DataRoot::find(lookup, dialogs);
}

std::string mods_folder(const Options& options) {
    return options.mods_dir.value_or((executable_folder() / "mods").u8string());
}

}  // namespace skynet::app
