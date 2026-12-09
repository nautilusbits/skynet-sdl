#include "storage/data_root.h"

#include <cctype>
#include <filesystem>
#include <system_error>

#include "retroeng/core/log.h"
#include "formats/game_data.h"
#include "storage/storage_choice.h"

namespace skynet::storage {

namespace {

namespace fs = std::filesystem;
using formats::GameDataLocator;

constexpr const char* data_folder = "gamedata";

constexpr const char* no_data_text =
    "No game data found: pass --data <dir> or set SKYNET_DATA to the folder "
    "holding MDMDMAP2.BSA.";

constexpr const char* explain_text =
    "SkyNET needs the original game's files.\n\n"
    "Pick the SkyNET folder: the one holding gamedata (with MDMDMAP2.BSA). "
    "Future Shock in its shock folder beside it is optional.\n\n"
    "The game remembers the folder; start it with --pick-data to change it.";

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

/// "C:/x/gamedata/" → "C:/x/gamedata"; a drive or "/" stays.
fs::path without_end_separator(const std::string& path) {
    const fs::path full = fs::u8path(path);
    if (!full.has_relative_path()) {
        return full;
    }
    std::string text = path;
    while (text.size() > 1 && (text.back() == '/' || text.back() == '\\')) {
        text.pop_back();
    }
    return fs::u8path(text);
}

/// A folder given by hand: a data folder of either game as before, else a
/// SkyNET root.
std::optional<std::string> given_data(const std::string& dir) {
    if (GameDataLocator::has_data(dir)) {
        return dir;
    }
    return StorageChoice::sky_net_data(dir);
}

DataFound given(const std::string& dir, const char* from, DataSource source) {
    if (std::optional<std::string> data = given_data(dir)) {
        return {source, *data, {}, {}};
    }
    return {DataSource::Missing, {}, {},
            std::string("No game data found in ") + dir + " (" + from + ")."};
}

std::string wrong_text(const std::string& picked) {
    return picked +
           "\n\nholds no SkyNET data: pick the folder with gamedata in it "
           "(gamedata/MDMDMAP2.BSA).\n\nPick again?";
}

/// Explain, then pick until a root or Cancel.
DataFound ask_root(const DataLookup& lookup, DataDialogs& dialogs) {
    const DataFound cancelled{DataSource::Cancelled, {}, {}, {}};
    if (dialogs.ask(explain_text) != DataReply::Ok) {
        return cancelled;
    }

    for (;;) {
        const std::optional<std::string> picked = dialogs.pick(lookup.remembered);
        if (!picked) {
            return cancelled;
        }

        if (std::optional<std::string> root = DataRoot::root_of(*picked)) {
            const std::optional<std::string> data = StorageChoice::sky_net_data(*root);
            return {DataSource::Picked, data.value_or(*root), *root, {}};
        }

        retroeng::Log::info("Data", "Not a SkyNET folder: " + *picked);
        if (dialogs.ask(wrong_text(*picked)) != DataReply::Ok) {
            return cancelled;
        }
    }
}

}  // namespace

std::optional<std::string> DataRoot::root_of(const std::string& picked) {
    const fs::path folder = without_end_separator(picked);
    const std::string text = folder.u8string();
    const std::optional<std::string> data = StorageChoice::sky_net_data(text);
    if (!data) {
        return std::nullopt;
    }

    // The archive straight in it: gamedata itself stands for its parent.
    const bool holds_archive = *data == text;
    const bool is_data_folder = same_name(folder.filename().u8string(), data_folder);
    if (holds_archive && is_data_folder && folder.has_parent_path()) {
        return folder.parent_path().u8string();
    }
    return text;
}

DataFound DataRoot::find(const DataLookup& lookup, DataDialogs& dialogs) {
    // Given by hand: that folder or an error, never another one.
    if (lookup.command) {
        return given(*lookup.command, "--data", DataSource::Command);
    }
    if (lookup.environment) {
        return given(*lookup.environment, "SKYNET_DATA", DataSource::Environment);
    }

    // --pick-data asks even when these hold data.
    if (lookup.ask != DataAsk::Always) {
        const std::optional<std::string> beside =
            GameDataLocator::locate(std::nullopt, std::nullopt, lookup.base_dirs);
        if (beside) {
            return {DataSource::BesideProgram, *beside, {}, {}};
        }

        const std::optional<std::string> kept =
            lookup.remembered ? StorageChoice::sky_net_data(*lookup.remembered)
                              : std::nullopt;
        if (kept) {
            return {DataSource::Remembered, *kept, *lookup.remembered, {}};
        }
    }

    if (lookup.ask == DataAsk::Never) {
        return {DataSource::Missing, {}, {}, no_data_text};
    }
    return ask_root(lookup, dialogs);
}

}  // namespace skynet::storage
