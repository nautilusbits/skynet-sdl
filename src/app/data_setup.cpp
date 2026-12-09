#include "app/data_setup.h"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <system_error>
#include <utility>

#include "app/mod_sync.h"
#include "app/storage_migration.h"
#include "formats/game_data.h"
#include "retroeng/core/log.h"
#include "storage/tree_paths.h"

namespace skynet::app {

namespace {

namespace fs = std::filesystem;
using formats::GameDataLocator;
using retroeng::Log;
using retroeng::MirrorCopy;
using retroeng::MirrorFile;
using retroeng::ModMirror;
using retroeng::platform::PickedTree;
using storage::FolderAccess;
using storage::StorageChoice;
using storage::StorageKind;
using storage::StoragePlan;
using storage::TreePaths;

constexpr const char* log_category = "Setup";
constexpr const char* copy_folder = "gamedata";
constexpr const char* mods_folder = "mods";
/// Future Shock's data beside SkyNET's (shock/GAMEDATA).
constexpr const char* shock_folder = "shock";
constexpr const char* logs_folder = "logs";
/// The picked trees' locations, in the app's folder.
constexpr const char* data_tree_key = "data-tree.txt";
constexpr const char* mods_tree_key = "mods-tree.txt";
/// Written once the older build's files have moved.
constexpr const char* migrated_file = "storage-moved.txt";
constexpr const char* content_scheme = "content://";
constexpr std::int64_t megabyte = 1024 * 1024;
constexpr int left_list = -1;

const std::string picker_hint =
    "In the picker, open the folder, tap Use this folder, then Allow.";
const std::string copy_failed = "Copying failed";
const std::string sync_failed = "Syncing the mods failed";

/// The root the user picks, in every dialog: gamedata required, shock optional.
const std::string root_folder =
    "the folder holding gamedata (and shock, for Future Shock, if you have it)";

const Prompt access_intro{
    "Play from your SkyNET folder?",
    "Copy your SkyNET folder from the PC to this device: " + root_folder +
        ", and mods if you have them.\n\n"
        "With All files access the game plays straight from it and keeps "
        "settings, saves and mods there. Switch it on for SkyNET on the next "
        "screen, then come back.\n\nOr copy the game into the app instead."};
const Prompt pick_intro{
    "Pick your SkyNET folder",
    "Pick your SkyNET folder on this device's storage: " + root_folder +
        ". The game reads and writes it in place.\n\n" + picker_hint};
const Prompt copy_intro{
    "Copy the game",
    "Copy your SkyNET folder to this device, then pick it: " + root_folder +
        ".\n\nIt is copied into the app once (about 270 MB). Its mods folder "
        "is synced at every start.\n\n" + picker_hint};
const Prompt no_data{
    "Not a SkyNET folder",
    "That folder has no gamedata folder with the SkyNET data (MDMDMAP2.BSA); "
    "Future Shock's shock folder alone is not enough.\n\nPick " + root_folder +
        "."};
const Prompt no_access{"No All files access",
                       "All files access is off for SkyNET, so the game "
                       "cannot play from your folder."};
const Prompt copy_broke{copy_failed,
                        "The game could not be copied (the folder could not be "
                        "read, or the device is full). Try again."};
const Prompt no_path{"Not on this device",
                     "That folder is not on this device's storage (a cloud, "
                     "the Downloads list?).\n\nIn the picker's menu, show the "
                     "internal storage, then pick your folder."};
const Prompt not_writable{"Folder is read-only",
                          "The game cannot write to that folder (settings, "
                          "saves, mods). Pick a folder on the internal "
                          "storage."};
const Prompt mods_lost{"Mods not synced",
                       "Your mods folder cannot be read any more: the game "
                       "keeps the last copy. Pick it again in Setup "
                       "(long-press the game's icon)."};
const Prompt no_mods{"No mods folder",
                     "The copied SkyNET folder has no mods folder. Choose your "
                     "mods folder in this menu."};
const Prompt mods_synced{"Mods synced",
                         "Your mods are up to date. OPTIONS > MODS turns them "
                         "on."};

Prompt lost(const std::string& folder) {
    return {"SkyNET folder not found",
            "The game cannot read " + folder +
                " any more (moved, deleted, or All files access switched "
                "off). Your files there stay there.\n\nPick it again on the "
                "next screen."};
}

Prompt no_space(std::int64_t needed) {
    const std::int64_t mb = (needed + megabyte - 1) / megabyte;
    return {"Not enough space", "Needs " + std::to_string(mb) +
                                    " MB free on this device. Free some "
                                    "space, then try again."};
}

std::string lower(std::string text) {
    std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return text;
}

const char* kind_name(StorageKind kind) {
    switch (kind) {
        case StorageKind::InPlace:
            return "in place";
        case StorageKind::Copied:
            return "copy";
        case StorageKind::Lost:
            return "folder lost";
        case StorageKind::AskAccess:
            return "no data, asking (in place or copy)";
        case StorageKind::CopyFlow:
            return "no data, asking (copy)";
    }
    return "?";
}

// The probe file in the picked folder, or in its gamedata/.
bool has_data(const std::vector<MirrorFile>& files) {
    const std::string probe = lower(GameDataLocator::probe_sky_net);
    const std::string nested = std::string(copy_folder) + "/" + probe;
    return std::any_of(files.begin(), files.end(), [&](const MirrorFile& file) {
        const std::string path = lower(file.path);
        return path == probe || path == nested;
    });
}

// The root of a folder picked to play in place: the folder holding
// gamedata. gamedata itself picked: its parent (settings, saves and mods
// beside it, Future Shock's shock/ found there); data under another name:
// that folder (as C# took it).
std::optional<std::string> root_of(const std::string& picked) {
    const std::optional<std::string> data = StorageChoice::sky_net_data(picked);
    if (!data) {
        return std::nullopt;
    }

    const fs::path folder = fs::u8path(picked).lexically_normal();
    const fs::path named = folder.has_filename() ? folder : folder.parent_path();
    const fs::path parent = named.parent_path();
    const bool data_itself = lower(named.filename().u8string()) == copy_folder;
    if (data_itself && !parent.empty() &&
        StorageChoice::sky_net_data(parent.u8string())) {
        return parent.u8string();
    }
    return picked;
}

// What the copy takes of a picked SkyNET folder: its data folders
// (gamedata/, shock/); a picked data folder itself (the probe at its top)
// whole. The mods are the sync's; anything else (videos, a whole storage
// picked) stays.
bool copied(const std::string& path, bool data_folder) {
    if (data_folder) {
        return true;
    }

    const std::size_t slash = path.find('/');
    if (slash == std::string::npos) {
        return false;
    }
    const std::string top = lower(path.substr(0, slash));
    return top == copy_folder || top == shock_folder;
}

// What the copy still needs: files missing or of another size there.
std::int64_t needed_bytes(const std::vector<MirrorCopy>& copies,
                          const std::string& root) {
    std::int64_t needed = 0;
    for (const MirrorCopy& copy : copies) {
        std::error_code error;
        const fs::path target = fs::u8path(root) / fs::u8path(copy.to);
        const std::uintmax_t size = fs::file_size(target, error);
        if (!error && static_cast<std::int64_t>(size) == copy.from.size) {
            continue;
        }
        needed += std::max<std::int64_t>(copy.from.size, 0);
    }
    return needed;
}

std::string read_text(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    std::string text((std::istreambuf_iterator<char>(in)),
                     std::istreambuf_iterator<char>());
    while (!text.empty() && (text.back() == '\n' || text.back() == '\r')) {
        text.pop_back();
    }
    return text;
}

}  // namespace

DataSetup::DataSetup(SetupUi& ui, SetupPlaces places)
    : ui_(ui), places_(std::move(places)), choice_(places_.app_folder) {}

std::string DataSetup::mods_of(const std::string& user_root) {
    return (fs::u8path(user_root) / mods_folder).u8string();
}

std::string DataSetup::logs_of(const std::string& user_root) {
    return (fs::u8path(user_root) / logs_folder).u8string();
}

std::string DataSetup::copy_root() const {
    return (fs::u8path(places_.external) / copy_folder).u8string();
}

std::string DataSetup::mods_dir() const { return mods_of(places_.external); }

std::optional<GameFiles> DataSetup::get(SetupMode mode) {
    move_old_files();
    const StoragePlan first = plan();
    // The kind only: no storage paths in logcat.
    Log::info(log_category, std::string("Start: ") + kind_name(first.kind));
    if (mode == SetupMode::Menu && first.data_dir) {
        return menu();
    }
    return start(first);
}

StoragePlan DataSetup::plan() {
    // A chosen folder that is gone is told and forgotten.
    const StoragePlan first = choice_.plan(ui_.access(), copy_root());
    if (first.kind != StorageKind::Lost) {
        return first;
    }

    ui_.tell(lost(choice_.folder().value_or("")));
    choice_.forget();
    return choice_.plan(ui_.access(), copy_root());
}

std::optional<GameFiles> DataSetup::start(const StoragePlan& plan) {
    if (plan.kind == StorageKind::InPlace) {
        return GameFiles{*plan.data_dir, choice_.folder().value_or("")};
    }

    if (plan.kind == StorageKind::Copied) {
        sync_mods(Report::Problems);
        return GameFiles{*plan.data_dir, places_.external};
    }

    // Asked first to play in place (the access already on: straight to the
    // folder); declined, refused or backed out of: the copy.
    const bool in_place =
        plan.kind == StorageKind::AskAccess &&
        (ui_.access() == FolderAccess::Granted ||
         ui_.ask(access_intro, "Allow", "Copy instead") == Answer::Yes);
    if (in_place) {
        if (const std::optional<std::string> root =
                choose_in_place(pick_intro, "Copy instead")) {
            return GameFiles{StorageChoice::sky_net_data(*root).value_or(*root),
                             *root};
        }
    }

    const std::optional<std::string> data = pick_and_copy(copy_intro, "Quit");
    if (!data) {
        return std::nullopt;
    }

    sync_mods(Report::Problems);
    return GameFiles{*data, places_.external};
}

std::optional<GameFiles> DataSetup::menu() {
    // The Setup shortcut: the folder, in place or copy, the mods; until Play.
    for (;;) {
        const StoragePlan now = plan();
        if (!now.data_dir) {
            return start(now);
        }

        const std::vector<Row> shown = rows(now.kind);
        std::vector<std::string> labels;
        for (const Row row : shown) {
            labels.push_back(row == Row::Play           ? "Play"
                             : row == Row::ChangeFolder ? "Choose another SkyNET folder"
                             : row == Row::ToCopy       ? "Copy the game into the app instead"
                             : row == Row::ToInPlace    ? "Play from your SkyNET folder in place"
                             : row == Row::CopyAgain    ? "Copy the game again"
                             : row == Row::PickMods     ? "Choose your mods folder"
                                                        : "Sync mods now");
        }

        const std::string where = now.kind == StorageKind::InPlace
                                      ? "Playing from " + choice_.folder().value_or("")
                                      : "Playing from the copy in the app";
        const int picked = ui_.choose(where, labels, "Quit");
        if (picked == left_list || picked >= static_cast<int>(shown.size())) {
            return std::nullopt;
        }

        switch (shown[static_cast<std::size_t>(picked)]) {
            case Row::Play:
                return start(now);
            case Row::ChangeFolder:
                move_to(choice_.folder().value_or(""));
                break;
            case Row::ToInPlace:
                move_to(places_.external);
                break;
            case Row::ToCopy:
                to_copy();
                break;
            case Row::CopyAgain:
                pick_and_copy(copy_intro, "Cancel");
                break;
            case Row::PickMods:
                pick_mods();
                break;
            case Row::SyncNow:
                sync_mods(Report::Always);
                break;
        }
    }
}

std::vector<DataSetup::Row> DataSetup::rows(StorageKind kind) {
    if (kind == StorageKind::InPlace) {
        return {Row::Play, Row::ChangeFolder, Row::ToCopy};
    }
    if (ui_.access() == FolderAccess::Unavailable) {
        return {Row::Play, Row::SyncNow, Row::PickMods, Row::CopyAgain};
    }
    return {Row::Play, Row::SyncNow, Row::PickMods, Row::ToInPlace, Row::CopyAgain};
}

void DataSetup::move_to(const std::string& current) {
    // A folder to play from in place; settings and saves follow.
    const std::optional<std::string> chosen = choose_in_place(pick_intro, "Cancel");
    if (!chosen || StorageMigration::same_folder(*chosen, current)) {
        return;
    }
    StorageMigration::copy_user_files(current, *chosen);
}

void DataSetup::to_copy() {
    // Back to the copy: settings and saves follow; no copy yet: pick and copy.
    const std::string from = choice_.folder().value_or("");
    if (!StorageChoice::find_copy(copy_root()) &&
        !pick_and_copy(copy_intro, "Cancel")) {
        return;
    }

    choice_.forget();
    StorageMigration::copy_user_files(from, places_.external);
}

std::optional<std::string> DataSetup::choose_in_place(const Prompt& intro,
                                                      const std::string& no) {
    // Back without the access: try again, or leave (copy instead, cancel).
    while (!ui_.request_access()) {
        if (ui_.ask(no_access, "Try again", no) == Answer::No) {
            return std::nullopt;
        }
    }

    // The SkyNET folder until one has the data and can be written.
    Prompt message = intro;
    while (ui_.ask(message, "Pick folder", no) == Answer::Yes) {
        const std::unique_ptr<PickedTree> tree = ui_.pick();
        if (!tree) {
            message = intro;
            continue;
        }

        const std::optional<std::string> path = path_of(*tree);
        if (!path) {
            message = no_path;
            continue;
        }
        const std::optional<std::string> root = root_of(*path);
        if (!root) {
            message = no_data;
            continue;
        }
        if (!StorageChoice::is_writable(*root)) {
            message = not_writable;
            continue;
        }

        choice_.choose(*root);
        return root;
    }
    return std::nullopt;
}

std::optional<std::string> DataSetup::path_of(const PickedTree& tree) const {
    // A SAF tree's path on the storage; a path tree (desktop) is its path.
    const std::string location = tree.location();
    if (location.compare(0, std::string(content_scheme).size(), content_scheme) != 0) {
        return location;
    }

    const std::optional<storage::TreeUri> uri = TreePaths::parse(location);
    if (!uri) {
        return std::nullopt;
    }
    return TreePaths::resolve(uri->authority, uri->document, places_.primary_root);
}

std::optional<std::string> DataSetup::pick_and_copy(const Prompt& intro,
                                                    const std::string& no) {
    // The SkyNET folder until one is copied (its data folder) or the user refuses.
    Prompt message = intro;
    while (ui_.ask(message, "Pick folder", no) == Answer::Yes) {
        const std::unique_ptr<PickedTree> tree = ui_.pick();
        if (!tree) {
            message = intro;
            continue;
        }

        ui_.progress("Copying the game", "Reading the folder...", 0, 0);
        std::vector<MirrorFile> files;
        std::string error;
        const bool listed = tree->list(files, &error);
        ui_.progress_done();
        if (!listed) {
            Log::warn(log_category, "Cannot list the picked folder: " + error);
            message = copy_broke;
            continue;
        }
        if (!has_data(files)) {
            message = no_data;
            continue;
        }

        keep(*tree, data_tree_key);
        if (const std::optional<Prompt> problem = copy_all(*tree, files)) {
            message = *problem;
            continue;
        }
        if (std::optional<std::string> data = StorageChoice::find_copy(copy_root())) {
            return data;
        }
        message = no_data;
    }
    return std::nullopt;
}

std::optional<Prompt> DataSetup::copy_all(PickedTree& tree,
                                          const std::vector<MirrorFile>& files) {
    // The picked folder, its mods/ aside (the sync's), into the copy folder.
    // Copy-only: nothing of the copy is removed. A file already there with
    // the same size and time is kept: copying again takes what changed.
    const std::string probe = lower(GameDataLocator::probe_sky_net);
    const bool data_folder =
        std::any_of(files.begin(), files.end(),
                    [&](const MirrorFile& file) { return lower(file.path) == probe; });
    std::vector<MirrorFile> wanted;
    std::copy_if(files.begin(), files.end(), std::back_inserter(wanted),
                 [&](const MirrorFile& file) { return copied(file.path, data_folder); });
    const std::vector<MirrorCopy> copies = ModMirror::into(wanted, "");

    std::error_code error;
    const std::string root = copy_root();
    fs::create_directories(fs::u8path(root), error);
    const std::int64_t needed = needed_bytes(copies, root);
    const fs::space_info space = fs::space(fs::u8path(root), error);
    if (!error && needed > static_cast<std::int64_t>(space.available)) {
        return no_space(needed);
    }

    // Marked while it runs: a copy cut short is copied again (find_copy).
    const fs::path running = fs::u8path(root) / StorageChoice::copy_running;
    std::ofstream(running, std::ios::binary);

    const auto shown = [this](const std::string& file, int done, int total) {
        ui_.progress("Copying the game", file, done, total);
    };
    const retroeng::platform::MirrorResult result = retroeng::platform::run_mirror(
        tree, copies, root, {}, retroeng::Refresh::Changed, nullptr,
        ModSync::per_file(shown));
    ui_.progress_done();
    if (!result.problem) {
        fs::remove(running, error);
        return std::nullopt;
    }

    // The details go to the log (logcat), the user gets a plain message.
    Log::warn(log_category, "Copying the game failed: " + *result.problem);
    return copy_broke;
}

void DataSetup::sync_mods(Report report) {
    // The mods folder picked apart, else the copied folder's mods/.
    // A picked tree no longer granted: the mods cannot be read.
    const bool apart = !kept(mods_tree_key).empty();
    std::unique_ptr<PickedTree> source = reopen(apart ? mods_tree_key : data_tree_key);
    if (apart && !source) {
        ui_.tell(mods_lost);
        return;
    }

    const std::optional<std::string> folder =
        !source ? std::nullopt
        : apart ? std::optional<std::string>("")
                : ModSync::folder(*source, mods_folder);
    if (!folder) {
        if (report == Report::Always) {
            ui_.tell(no_mods);
        }
        return;
    }

    // The progress shows once a file is copied: a start with nothing new shows nothing.
    bool shown = false;
    const auto progress = [this, &shown](const std::string& file, int done, int total) {
        shown = true;
        ui_.progress("Syncing your mods", file, done, total);
    };
    const SyncResult result = ModSync::run(*source, *folder, mods_dir(), progress);
    if (shown) {
        ui_.progress_done();
    }

    if (result.outcome == SyncOutcome::Done && report == Report::Problems) {
        return;
    }
    if (result.outcome == SyncOutcome::Done) {
        ui_.tell(mods_synced);
        return;
    }
    if (result.outcome == SyncOutcome::NoAccess) {
        ui_.tell(mods_lost);
        return;
    }
    Log::warn(log_category, "Syncing the mods failed: " + result.problem);
    ui_.tell({sync_failed, result.problem + "\n\nThe game keeps the last copy."});
}

void DataSetup::pick_mods() {
    const std::unique_ptr<PickedTree> tree = ui_.pick();
    if (!tree) {
        return;
    }
    keep(*tree, mods_tree_key);
    sync_mods(Report::Always);
}

void DataSetup::move_old_files() {
    // An older build kept the mods (baked maps among them) in the internal
    // folder: they move to the copy's install folder, once.
    const fs::path files = fs::u8path(places_.app_folder);
    const fs::path marker = files / migrated_file;
    std::error_code error;
    if (fs::exists(marker, error) || StorageMigration::same_folder(places_.app_folder, places_.external)) {
        return;
    }

    const fs::path old_mods = files / mods_folder;
    const bool moving = fs::is_directory(old_mods, error);
    if (moving) {
        ui_.progress("Moving your files", "Mods and baked maps...", 0, 0);
    }
    try {
        fs::create_directories(fs::u8path(places_.external));
        StorageMigration::move_tree(old_mods.u8string(), mods_dir());
        std::ofstream(marker, std::ios::binary);
    } catch (const fs::filesystem_error& failure) {
        Log::warn(log_category, std::string("Moving the old files failed: ") + failure.what());
        ui_.tell({"Moving your files failed", "The game tries again at the next start."});
    }
    if (moving) {
        ui_.progress_done();
    }
}

void DataSetup::keep(const PickedTree& tree, const char* key) const {
    // The picked tree's location (its grant is persistable), for later starts.
    std::error_code error;
    fs::create_directories(fs::u8path(places_.app_folder), error);
    std::ofstream(fs::u8path(places_.app_folder) / key,
                  std::ios::binary | std::ios::trunc)
        << tree.location();
}

std::string DataSetup::kept(const char* key) const {
    return read_text(fs::u8path(places_.app_folder) / key);
}

std::unique_ptr<PickedTree> DataSetup::reopen(const char* key) const {
    const std::string location = kept(key);
    if (location.empty()) {
        return nullptr;
    }
    return PickedTree::reopen(location);
}

}  // namespace skynet::app
