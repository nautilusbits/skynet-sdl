#include "storage/storage_choice.h"

#include <cctype>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <system_error>
#include <utility>

#include "formats/game_data.h"

namespace skynet::storage {

namespace {

namespace fs = std::filesystem;
using formats::GameDataLocator;

/// The choice's file in the app's folder (the C# app's name: an update
/// keeps the player's choice).
constexpr const char* file_name = "data-folder.txt";
constexpr const char* probe_name = ".write-test";
constexpr const char* data_folder = "gamedata";

bool same_name(const std::string& a, const char* b) {
    const std::string other(b);
    if (a.size() != other.size()) {
        return false;
    }
    for (std::size_t i = 0; i < a.size(); ++i) {
        if (std::tolower(static_cast<unsigned char>(a[i])) !=
            std::tolower(static_cast<unsigned char>(other[i]))) {
            return false;
        }
    }
    return true;
}

std::string trimmed(std::string text) {
    const auto space = [](char c) {
        return std::isspace(static_cast<unsigned char>(c)) != 0;
    };
    while (!text.empty() && space(text.back())) {
        text.pop_back();
    }
    std::size_t start = 0;
    while (start < text.size() && space(text[start])) {
        ++start;
    }
    return text.substr(start);
}

}  // namespace

StorageChoice::StorageChoice(std::string app_folder)
    : app_folder_(std::move(app_folder)) {}

std::string StorageChoice::choice_file() const {
    return (fs::u8path(app_folder_) / file_name).u8string();
}

std::optional<std::string> StorageChoice::folder() const {
    std::ifstream in(fs::u8path(choice_file()), std::ios::binary);
    if (!in) {
        return std::nullopt;
    }

    std::string folder = trimmed(std::string(
        std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()));
    if (folder.empty()) {
        return std::nullopt;
    }
    return folder;
}

void StorageChoice::choose(const std::string& folder) const {
    std::error_code error;
    fs::create_directories(fs::u8path(app_folder_), error);
    std::ofstream(fs::u8path(choice_file()), std::ios::binary | std::ios::trunc)
        << folder;
}

void StorageChoice::forget() const {
    std::error_code error;
    fs::remove(fs::u8path(choice_file()), error);
}

StoragePlan StorageChoice::plan(FolderAccess access,
                                const std::string& copy_root) const {
    // A chosen folder plays only with the access, its data and a write.
    if (const std::optional<std::string> chosen = folder()) {
        const std::optional<std::string> data =
            access == FolderAccess::Granted
                ? sky_net_data(*chosen)
                : std::nullopt;
        if (data && is_writable(*chosen)) {
            return {StorageKind::InPlace, data};
        }
        return {StorageKind::Lost, std::nullopt};
    }

    if (std::optional<std::string> copy = find_copy(copy_root)) {
        return {StorageKind::Copied, std::move(copy)};
    }

    return {access == FolderAccess::Unavailable ? StorageKind::CopyFlow
                                                : StorageKind::AskAccess,
            std::nullopt};
}

std::optional<std::string> StorageChoice::find_copy(
    const std::string& copy_root) {
    std::error_code error;
    const fs::path root = fs::u8path(copy_root);
    if (!fs::is_directory(root, error) || fs::exists(root / copy_running, error)) {
        return std::nullopt;
    }

    if (std::optional<std::string> dir = sky_net_data(copy_root)) {
        return dir;
    }

    // The probe at any depth: the folder holding it.
    fs::recursive_directory_iterator walk(
        root, fs::directory_options::skip_permission_denied, error);
    for (; !error && walk != fs::recursive_directory_iterator();
         walk.increment(error)) {
        if (same_name(walk->path().filename().u8string(),
                      GameDataLocator::probe_sky_net)) {
            return walk->path().parent_path().u8string();
        }
    }
    return std::nullopt;
}

std::optional<std::string> StorageChoice::sky_net_data(const std::string& root) {
    const auto holds = [](const std::string& dir) {
        return GameDataLocator::find_file(dir, GameDataLocator::probe_sky_net)
            .has_value();
    };
    if (holds(root)) {
        return root;
    }

    // gamedata/ spelt as on disk (GAMEDATA from a DOS copy).
    std::error_code error;
    fs::directory_iterator walk(fs::u8path(root), error);
    for (; !error && walk != fs::directory_iterator(); walk.increment(error)) {
        const std::string name = walk->path().filename().u8string();
        std::error_code kind;
        if (!same_name(name, data_folder) || !walk->is_directory(kind)) {
            continue;
        }
        const std::string dir = walk->path().u8string();
        if (holds(dir)) {
            return dir;
        }
    }
    return std::nullopt;
}

bool StorageChoice::is_writable(const std::string& folder) {
    const fs::path probe = fs::u8path(folder) / probe_name;
    {
        std::ofstream out(probe, std::ios::binary | std::ios::trunc);
        if (!out) {
            return false;
        }
    }

    std::error_code error;
    return fs::remove(probe, error) && !error;
}

}  // namespace skynet::storage
