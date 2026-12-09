#include "app/mod_sync.h"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <set>
#include <utility>
#include <system_error>
#include <vector>

#include "formats/game_data.h"
#include "world/baking/block_store.h"

namespace skynet::app {

namespace {

namespace fs = std::filesystem;
using retroeng::MirrorCopy;
using retroeng::MirrorFile;
using retroeng::platform::MirrorProgress;
using retroeng::ModMirror;
using retroeng::Refresh;
using retroeng::platform::PickedTree;

/// Beside the mods folder: the top-level mods synced before, one a line.
constexpr const char* manifest_name = "mods-synced.txt";
constexpr const char* zip_suffix = ".zip";

std::string lower(std::string text) {
    std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return text;
}

std::string top_of(const std::string& path) {
    return path.substr(0, path.find('/'));
}

// The system mods' names ("skynet", "skynet.zip"): the game bakes them, a
// sync never copies or removes them.
bool is_system(const std::string& top) {
    const std::string name = lower(top);
    for (const formats::GameKind game :
         {formats::GameKind::SkyNet, formats::GameKind::FutureShock}) {
        const std::string system = baking::BlockStore::system_mod_name(game);
        if (name == system || name == system + zip_suffix) {
            return true;
        }
    }
    return false;
}

std::set<std::string> read_manifest(const fs::path& file) {
    std::set<std::string> names;
    std::ifstream in(file, std::ios::binary);
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        if (!line.empty()) {
            names.insert(line);
        }
    }
    return names;
}

void write_manifest(const fs::path& file, const std::set<std::string>& names) {
    std::ofstream out(file, std::ios::binary | std::ios::trunc);
    for (const std::string& name : names) {
        out << name << '\n';
    }
}

}  // namespace

std::function<void(const MirrorProgress&)> ModSync::per_file(
    Progress progress) {
    // run_mirror reports each chunk: one call as a file starts and one as
    // it is done ("MAP.210", 3 of 9).
    std::string path;
    int done = -1;
    return [progress = std::move(progress), path, done](
               const MirrorProgress& state) mutable {
        if (!progress || (state.path == path && state.files_done == done)) {
            return;
        }
        path = state.path;
        done = state.files_done;
        progress(state.path, state.files_done, state.files_total);
    };
}

std::optional<std::string> ModSync::folder(PickedTree& source,
                                           std::string_view name) {
    std::vector<MirrorFile> files;
    std::string error;
    if (!source.list(files, &error)) {
        return std::nullopt;
    }

    const std::string wanted = lower(std::string(name));
    for (const MirrorFile& file : files) {
        const std::size_t slash = file.path.find('/');
        if (slash != std::string::npos &&
            lower(file.path.substr(0, slash)) == wanted) {
            return file.path.substr(0, slash);
        }
    }
    return std::nullopt;
}

SyncResult ModSync::run(PickedTree& source, const std::string& folder,
                        const std::string& mods_dir, const Progress& progress) {
    std::vector<MirrorFile> files;
    std::string error;
    if (!source.list(files, &error)) {
        return {SyncOutcome::NoAccess, error};
    }

    // The mods folder's files, mapped to the game's mods folder.
    const std::string prefix = folder.empty() ? "" : folder + "/";
    std::vector<MirrorCopy> copies;
    std::set<std::string> tops;
    bool system_only = false;
    for (const MirrorFile& file : files) {
        if (file.path.compare(0, prefix.size(), prefix) != 0) {
            continue;
        }
        std::string to = file.path.substr(prefix.size());
        if (to.empty()) {
            continue;
        }
        if (is_system(top_of(to))) {
            system_only = true;
            continue;
        }
        tops.insert(top_of(to));
        copies.push_back({file, std::move(to)});
    }

    // Only the system mods there (the game bakes its own): nothing to sync,
    // nothing removed. An empty listing still goes to run_mirror, which
    // reports it (a lost grant reads as an empty folder).
    if (copies.empty() && system_only) {
        return {};
    }

    // Scopes: the mods there now and the ones synced before.
    const fs::path mods = fs::u8path(mods_dir);
    const fs::path manifest = mods.parent_path() / manifest_name;
    std::set<std::string> owned = read_manifest(manifest);
    owned.insert(tops.begin(), tops.end());
    const std::vector<std::string> scopes(owned.begin(), owned.end());

    std::error_code made;
    fs::create_directories(mods, made);
    const retroeng::platform::MirrorResult result = retroeng::platform::run_mirror(
        source, copies, mods_dir, scopes, Refresh::Changed, nullptr,
        per_file(progress));

    // A run with a problem removed nothing: its mods stay owned.
    if (result.problem) {
        write_manifest(manifest, owned);
        return {SyncOutcome::Failed, *result.problem};
    }
    write_manifest(manifest, tops);
    return {};
}

}  // namespace skynet::app
