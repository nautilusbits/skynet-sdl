// Port of SkyNet.Game/Baking/BlockStore.cs.

#include "world/baking/block_store.h"

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#else
#include <dlfcn.h>
#include <fcntl.h>
#include <unistd.h>

#include <cerrno>
#endif

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <exception>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <sstream>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "retroeng/core/file_io.h"
#include "retroeng/core/job_system.h"
#include "retroeng/core/log.h"
#include "retroeng/core/mod_stack.h"
#include "retroeng/core/mounts.h"
#include "retroeng/core/virtual_file_system.h"
#include "world/baking/map_baker.h"
#include "world/missions/mission_generator.h"
#include "assets/mods/map_layer.h"
#include "assets/mods/map_terrains.h"
#include "assets/mods/mod_rules.h"

namespace skynet::baking {
namespace {

std::string lower(std::string text) {
    for (char& c : text) {
        if (c >= 'A' && c <= 'Z') {
            c = static_cast<char>(c - 'A' + 'a');
        }
    }
    return text;
}

bool ends_with_ignoring_case(const std::string& text, const char* suffix) {
    const std::size_t length = std::char_traits<char>::length(suffix);
    if (text.size() < length) {
        return false;
    }
    return lower(text.substr(text.size() - length)) == lower(suffix);
}

bool starts_with_ignoring_case(const std::string& text, const char* prefix) {
    const std::size_t length = std::char_traits<char>::length(prefix);
    if (text.size() < length) {
        return false;
    }
    return lower(text.substr(0, length)) == lower(prefix);
}

std::string join(const std::string& folder, const std::string& name) {
    return (std::filesystem::u8path(folder) / name).u8string();
}

// A new file of `size` bytes in one write: a stream writes 4 KB chunks, each
// a request to Android's shared storage (FUSE): 44 000 write calls a SkyNET
// bake there, 900 this way.
bool write_whole(const std::filesystem::path& path, const void* data,
                 std::size_t size) {
#if defined(_WIN32)
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out.write(static_cast<const char*>(data),
              static_cast<std::streamsize>(size));
    out.close();
    return static_cast<bool>(out);
#else
    const int fd =
        ::open(path.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0666);
    if (fd < 0) {
        return false;
    }

    const auto* bytes = static_cast<const char*>(data);
    std::size_t done = 0;
    while (done < size) {
        const ssize_t n = ::write(fd, bytes + done, size - done);
        if (n < 0 && errno == EINTR) {
            continue;
        }
        if (n <= 0) {
            break;
        }
        done += static_cast<std::size_t>(n);
    }
    const bool closed = ::close(fd) == 0;
    return done == size && closed;
#endif
}

std::int64_t micros(std::chrono::steady_clock::duration span) {
    return std::chrono::duration_cast<std::chrono::microseconds>(span).count();
}

double milliseconds_since(std::chrono::steady_clock::time_point start) {
    return std::chrono::duration<double, std::milli>(
               std::chrono::steady_clock::now() - start)
        .count();
}

/// The stamp file's suffix, beside the system mod's folder.
constexpr const char* stamp_suffix = ".stamp";
/// A file being written, beside the one it replaces.
constexpr const char* temp_suffix = ".tmp";
/// Older builds' containers of the same content.
constexpr const char* zip_suffix = ".zip";
constexpr const char* pak_suffix = ".pak";

/// Each entry of a folder: name, size and time (a folder's name only), the
/// names `skip` says left out.
void append_entries(std::ostringstream& text,
                    const std::filesystem::path& root,
                    const std::function<bool(const std::string&)>& skip = {}) {
    std::error_code error;
    if (!std::filesystem::is_directory(root, error)) {
        return;
    }

    std::vector<std::filesystem::directory_entry> entries;
    for (const auto& entry :
         std::filesystem::directory_iterator(root, error)) {
        entries.push_back(entry);
    }
    std::sort(entries.begin(), entries.end(),
              [](const auto& a, const auto& b) {
                  return a.path().filename().u8string() <
                         b.path().filename().u8string();
              });

    text << "in " << root.u8string() << "\n";
    for (const auto& entry : entries) {
        const std::string name = entry.path().filename().u8string();
        if (skip && skip(name)) {
            continue;
        }

        long long size = -1;
        long long time = 0;
        if (entry.is_regular_file(error)) {
            size = static_cast<long long>(entry.file_size(error));
            time = static_cast<long long>(
                entry.last_write_time(error).time_since_epoch().count());
        }
        text << name << ' ' << size << ' ' << time << "\n";
    }
}

/// The file of the module the baker's code is in (the executable, or
/// Android's libmain.so); empty when unknown.
std::filesystem::path code_module() {
#if defined(_WIN32)
    std::wstring buffer(MAX_PATH, L'\0');
    const DWORD length = GetModuleFileNameW(
        nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
    buffer.resize(length);
    return std::filesystem::path(buffer);
#else
    Dl_info info{};
    if (dladdr(reinterpret_cast<void*>(&code_module), &info) != 0 &&
        info.dli_fname != nullptr) {
        return std::filesystem::path(info.dli_fname);
    }
    return {};
#endif
}

/// The module the baker's code is in, as size and time: a new build of the
/// game changes it (C#: the assemblies' ModuleVersionId).
std::string build_stamp() {
    std::error_code error;
    const std::filesystem::path exe = code_module();
    if (exe.empty()) {
        return "unknown";
    }

    const auto size = std::filesystem::file_size(exe, error);
    const auto time = std::filesystem::last_write_time(exe, error);
    if (error) {
        return "unknown";
    }
    return std::to_string(static_cast<unsigned long long>(size)) + " " +
           std::to_string(
               static_cast<long long>(time.time_since_epoch().count()));
}

std::string kb(std::size_t bytes) {
    return std::to_string(bytes / 1024);
}

}  // namespace

std::string BlockStore::system_mod_name(formats::GameKind game) {
    return game == formats::GameKind::FutureShock ? "shock" : "skynet";
}

BlockStore::BlockStore(std::string mods_directory,
                       std::string cache_directory,
                       const formats::GameData& data)
    : mods_directory_(
          std::filesystem::absolute(std::filesystem::u8path(mods_directory))
              .u8string()),
      cache_directory_(
          std::filesystem::absolute(std::filesystem::u8path(cache_directory))
              .u8string()),
      data_(data) {}

BlockStore::BlockStore(std::string mods_directory,
                       const formats::GameData& data)
    : BlockStore(mods_directory, mods_directory, data) {}

BlockStore::~BlockStore() { unmount(); }

std::string BlockStore::folder() const {
    return (std::filesystem::u8path(cache_directory_) /
            system_mod_name(data_.game()))
        .u8string();
}

std::string BlockStore::stamp_path() const { return folder() + stamp_suffix; }

std::string BlockStore::file_of(const std::string& path) const {
    return (std::filesystem::u8path(folder()) / std::filesystem::u8path(path))
        .u8string();
}

bool BlockStore::has_files() const {
    std::error_code error;
    const std::filesystem::path root = std::filesystem::u8path(folder());
    return std::filesystem::is_directory(root / maps_folder, error) ||
           std::filesystem::is_directory(root / missions_folder, error);
}

void BlockStore::write_file(const std::string& path, const void* data,
                            std::size_t size) const {
    const std::filesystem::path file = std::filesystem::u8path(file_of(path));
    std::filesystem::path temp = file;
    temp += temp_suffix;
    std::filesystem::create_directories(file.parent_path());

    std::error_code error;
    if (write_whole(temp, data, size)) {
        std::filesystem::rename(temp, file, error);
        if (!error) {
            return;
        }
    }

    std::error_code ignored;
    std::filesystem::remove(temp, ignored);
    throw std::runtime_error(
        path + " cannot be written" +
        (error ? " (" + error.message() + ")" : std::string()));
}

// What the blocks of `maps` depend on, cheap to gather: the maps, the format
// and tool versions, the game's build, every data file's size and time, the
// baked files' and the mods folder's entries. A block's real inputs (fresh()) are all
// in there: when the stamp is the same, so is each block's source hash.
std::string BlockStore::stamp(const std::vector<int>& maps) const {
    std::ostringstream text;
    text << "maps ";
    for (std::size_t i = 0; i < maps.size(); ++i) {
        text << (i == 0 ? "" : ",") << maps[i];
    }
    text << "\nblock " << MapBlock::format_version << " tool "
         << MapBaker::tool_version << "\nbuild " << build_stamp() << "\n";

    append_entries(text, data_.dir());
    if (data_.sky_net_dir() && *data_.sky_net_dir() != data_.dir()) {
        append_entries(text, *data_.sky_net_dir());
    }
    append_entries(text, mods_directory_,
                   [this](const std::string& name) { return not_an_input(name); });

    // A file half written (a bake cut short) is none of them.
    const auto half_written = [](const std::string& name) {
        return ends_with_ignoring_case(name, temp_suffix);
    };
    const std::filesystem::path root = std::filesystem::u8path(folder());
    for (const char* part : {maps_folder, ground_folder, missions_folder}) {
        append_entries(text, root / part, half_written);
    }
    return text.str();
}

// The mods folder's files no block reads: the data sets' system files there
// (an older build's ZIP, stamp, temp and .pak).
bool BlockStore::not_an_input(const std::string& name) const {
    for (const formats::GameKind game :
         {formats::GameKind::SkyNet, formats::GameKind::FutureShock}) {
        if (starts_with_ignoring_case(name,
                                      (system_mod_name(game) + ".").c_str())) {
            return true;
        }
    }
    return false;
}

std::optional<std::string> BlockStore::read_stamp() const {
    std::ifstream in(std::filesystem::u8path(stamp_path()), std::ios::binary);
    if (!in) {
        return std::nullopt;
    }
    std::ostringstream text;
    text << in.rdbuf();
    return text.str();
}

// Written after the check, so the files' times in it are those checked; a
// failed write only costs a check.
void BlockStore::write_stamp(const std::string& text) const {
    std::error_code error;
    std::filesystem::create_directories(
        std::filesystem::u8path(cache_directory_), error);
    std::ofstream out(std::filesystem::u8path(stamp_path()),
                      std::ios::binary | std::ios::trunc);
    out << text;
    if (!out) {
        retroeng::Log::warn(
            "Bake", system_mod_name(data_.game()) + stamp_suffix +
                        " cannot be written: the blocks are checked at "
                        "every start");
    }
}

// After a bake of every map the last check found stale (each baked): all its
// maps are fresh, so the next start skips the check. The stamp is taken now,
// with the files as written.
void BlockStore::stamp_baked(
    const std::vector<int>& maps,
    const std::vector<char>& baked) {
    if (!checked_ ||
        std::find(baked.begin(), baked.end(), 0) != baked.end()) {
        return;
    }
    for (int number : checked_->stale) {
        if (std::find(maps.begin(), maps.end(), number) == maps.end()) {
            return;
        }
    }

    checked_->stale.clear();
    write_stamp(stamp(checked_->maps));
}

std::unique_ptr<retroeng::FolderMount> BlockStore::open_folder() const {
    if (!has_files()) {
        return nullptr;
    }
    return std::make_unique<retroeng::FolderMount>(folder());
}

void BlockStore::remove_legacy() {
    if (!has_files()) {
        return;
    }

    namespace fs = std::filesystem;
    const auto remove = [](const fs::path& file) {
        std::error_code error;
        if (!fs::is_regular_file(file, error)) {
            return;
        }
        if (fs::remove(file, error)) {
            retroeng::Log::info("Bake", file.filename().u8string() +
                                            " (an older build's cache) "
                                            "deleted");
        } else {
            retroeng::Log::warn("Bake", file.filename().u8string() +
                                            " (an older build's cache) "
                                            "cannot be deleted");
        }
    };

    const fs::path mods = fs::u8path(mods_directory_);
    const fs::path cache = fs::u8path(cache_directory_);
    const std::string name = system_mod_name(data_.game());
    const std::string zip = name + zip_suffix;
    std::error_code error;
    if (fs::is_regular_file(mods / (zip + stamp_suffix), error)) {
        remove(mods / zip);
        remove(mods / (zip + stamp_suffix));
    }
    if (cache != mods) {
        for (const char* suffix : {"", stamp_suffix, temp_suffix}) {
            remove(cache / (zip + suffix));
        }
    }
    remove(mods / (name + pak_suffix));
}

bool BlockStore::fresh(retroeng::FolderMount& files, const std::string& path,
                       BakeInputs& inputs) {
    try {
        const std::optional<std::vector<std::uint8_t>> bytes =
            files.try_read_all_bytes(path);
        if (!bytes) {
            return false;
        }

        const MapBlock::Source source =
            MapBlock::read_source(formats::ByteSpan{*bytes});
        const bool has_ground = source.ground_path.empty() ||
                                files.exists(source.ground_path);
        return has_ground && MapBaker::current_source_hash(
                                 inputs, source.inputs) == source.hash;
    } catch (const std::exception&) {
        return false;
    }
}

std::vector<int> BlockStore::stale(
    bool all, const std::vector<int>* only,
    const std::function<void(int, int)>& progress) {
    std::vector<int> maps = only != nullptr ? *only : MapBaker::map_numbers(data_);
    checked_ = Checked{maps, maps};
    if (all || !has_files()) {
        return maps;
    }

    // The inputs as at the last check that found these maps fresh: nothing
    // to read again.
    const std::string now = stamp(maps);
    if (read_stamp() == now) {
        checked_->stale.clear();
        return {};
    }

    // (0, n) first: listing the files and the inputs is the slow part on a
    // phone's shared storage.
    const int total = static_cast<int>(maps.size());
    if (progress) {
        progress(0, total);
    }
    const std::unique_ptr<retroeng::FolderMount> files = open_folder();
    std::vector<int> result;
    const formats::GameData::Hold hold(data_);
    BakeInputs inputs(data_, BakeTables::shipped());
    int done = 0;
    for (int number : maps) {
        if (!fresh(*files, MapBaker::path_of(number), inputs)) {
            result.push_back(number);
        }
        if (progress) {
            progress(++done, total);
        }
    }

    checked_->stale = result;
    if (result.empty()) {
        write_stamp(now);
    }
    return result;
}

int BlockStore::bake(const std::vector<int>& maps,
                     const std::function<void(int, int)>& progress) {
    if (maps.empty()) {
        return 0;
    }

    const std::chrono::steady_clock::time_point clock =
        std::chrono::steady_clock::now();
    std::vector<char> baked(maps.size(), 0);
    std::atomic<std::size_t> bytes{0};
    std::set<std::string> grounds;
    std::mutex grounds_mutex;
    std::exception_ptr error;
    std::mutex error_mutex;
    // Every map reads the same archives, banks, models and tables, and the
    // maps on one WLD share its ground: each read and made once.
    BakeTables shipped = BakeTables::shipped();
    shipped.memo = std::make_shared<BakeMemo>();
    const formats::GameData::Hold hold(data_);

    // A map's files, written as soon as it is baked; the ground layer its WLD
    // shares by the first map of it (the same name, the same bytes).
    // The workers' time apart: making the blocks, writing them (the log's
    // summary).
    std::atomic<std::int64_t> making_us{0};
    std::atomic<std::int64_t> writing_us{0};
    const auto bake_map = [&](std::size_t at) {
        const std::string path = MapBaker::path_of(maps[at]);
        const std::chrono::steady_clock::time_point start =
            std::chrono::steady_clock::now();
        const std::optional<MapBlock> block =
            MapBaker::bake(data_, maps[at], nullptr, &shipped);
        const std::chrono::steady_clock::time_point made =
            std::chrono::steady_clock::now();
        making_us.fetch_add(micros(made - start));
        if (!block) {
            std::error_code ignored;
            std::filesystem::remove(std::filesystem::u8path(file_of(path)),
                                    ignored);
            return;
        }

        if (block->ground) {
            const MapGround& ground = *block->ground;
            bool first = false;
            {
                const std::lock_guard<std::mutex> lock(grounds_mutex);
                first = grounds.insert(lower(ground.path())).second;
            }
            if (first) {
                const std::vector<std::uint8_t> layer = ground.to_bytes();
                write_file(ground.path(), layer.data(), layer.size());
                bytes.fetch_add(layer.size());
            }
        }

        const std::vector<std::uint8_t> body = block->to_bytes();
        write_file(path, body.data(), body.size());
        bytes.fetch_add(body.size());
        writing_us.fetch_add(micros(std::chrono::steady_clock::now() - made));
        baked[at] = 1;
    };

    std::atomic<int> done{0};
    const int total = static_cast<int>(maps.size());
    // One map per job on the pool's background queue; the caller only
    // reports (it draws the progress, so it never takes a map itself: that
    // could hold the window for seconds).
    retroeng::JobSystem& pool = retroeng::JobSystem::shared();
    const retroeng::JobHandle handle = pool.schedule_parallel_for(
        total, 1,
        [&](int i) {
            try {
                bake_map(static_cast<std::size_t>(i));
            } catch (...) {
                const std::lock_guard<std::mutex> lock(error_mutex);
                if (!error) {
                    error = std::current_exception();
                }
            }
            done.fetch_add(1);
        },
        {}, retroeng::JobPriority::Background);

    // The jobs use this function's locals: they finish however it leaves
    // (a progress call that throws included).
    struct Finish {
        retroeng::JobSystem& pool;
        retroeng::JobHandle handle;
        ~Finish() { pool.wait(handle); }
    };
    const Finish finish{pool, handle};

    // The count every 50 ms while it changes (C#: a line per change, not
    // per map).
    constexpr std::chrono::milliseconds poll{50};
    int shown = -1;
    while (!handle.is_completed()) {
        const int d = done.load();
        if (d != shown && progress) {
            shown = d;
            progress(d, total);
        }
        std::this_thread::sleep_for(poll);
    }

    if (error) {
        std::rethrow_exception(error);
    }
    if (progress) {
        progress(total, total);
    }

    const bool remount = stack_ != nullptr;
    unmount();
    std::set<std::string> written;
    for (int number : maps) {
        written.insert(lower(MapBaker::path_of(number)));
    }
    remove_unused_grounds(grounds, written);

    const auto baked_blocks =
        static_cast<int>(std::count(baked.begin(), baked.end(), 1));
    retroeng::Log::info(
        "Bake",
        std::to_string(baked_blocks) + " of " + std::to_string(maps.size()) +
            " maps baked in " +
            std::to_string(static_cast<int>(milliseconds_since(clock))) +
            " ms, " + kb(bytes.load()) + " KB with " +
            std::to_string(grounds.size()) + " grounds written into " +
            folder() + " (workers: " +
            std::to_string(making_us.load() / 1000) + " ms making, " +
            std::to_string(writing_us.load() / 1000) + " ms writing)");
    remove_legacy();
    stamp_baked(maps, baked);
    if (remount) {
        mount();
    }

    return baked_blocks;
}

void BlockStore::remove_unused_grounds(
    std::set<std::string> used, const std::set<std::string>& written) const {
    const std::unique_ptr<retroeng::FolderMount> files = open_folder();
    if (!files) {
        return;
    }

    const std::vector<std::string> paths =
        files->enumerate(std::string(maps_folder) + "/");
    for (const std::string& path : paths) {
        if (written.count(lower(path)) ||
            !ends_with_ignoring_case(path, ".block")) {
            continue;
        }
        const std::optional<std::string> ground = ground_of(*files, path);
        if (ground && !ground->empty()) {
            used.insert(lower(*ground));
        }
    }

    for (const std::string& path : paths) {
        if (ends_with_ignoring_case(path, ".ground") &&
            !used.count(lower(path))) {
            std::error_code ignored;
            std::filesystem::remove(std::filesystem::u8path(file_of(path)),
                                    ignored);
        }
    }
}

std::optional<std::string> BlockStore::ground_of(retroeng::FolderMount& files,
                                                 const std::string& path) {
    try {
        const std::optional<std::vector<std::uint8_t>> bytes =
            files.try_read_all_bytes(path);
        if (!bytes) {
            return std::nullopt;
        }
        return MapBlock::read_source(formats::ByteSpan{*bytes}).ground_path;
    } catch (const std::exception&) {
        return std::nullopt;
    }
}

// ---------------------------------------------------------------- missions

bool BlockStore::fresh_mission(retroeng::FolderMount& files,
                               const formats::GameData& data,
                               const missions::Mission& mission,
                               std::optional<int> next) {
    try {
        const std::optional<std::vector<std::uint8_t>> bytes =
            files.try_read_all_bytes(
                missions::MissionFile::path_of(mission.number));
        if (!bytes) {
            return false;
        }

        const missions::MissionFile file = missions::MissionFile::parse(
            std::string_view(reinterpret_cast<const char*>(bytes->data()),
                             bytes->size()));
        const std::string& hash = file.world().source_hash();
        return missions::MissionGenerator::current_source_hash(
                   data, mission, next, file.world().inputs()) == hash;
    } catch (const std::exception&) {
        return false;
    }
}

std::vector<missions::Mission> BlockStore::stale_missions(bool all) {
    const missions::MissionTable& table =
        missions::MissionTable::for_game(data_.game());
    if (all || !has_files()) {
        return table.missions();
    }

    const std::unique_ptr<retroeng::FolderMount> files = open_folder();

    std::vector<missions::Mission> stale;
    for (const missions::Mission& mission : table.missions()) {
        const std::optional<missions::Mission> after = table.after(mission);
        if (!fresh_mission(*files, data_, mission,
                           after ? std::optional<int>(after->number)
                                 : std::nullopt)) {
            stale.push_back(mission);
        }
    }

    return stale;
}

int BlockStore::bake_missions(
    const std::vector<missions::Mission>& missions) {
    if (missions.empty()) {
        return 0;
    }

    const std::chrono::steady_clock::time_point clock =
        std::chrono::steady_clock::now();
    std::vector<missions::MissionFile> files;
    files.reserve(missions.size());
    for (const missions::Mission& mission : missions) {
        files.push_back(missions::MissionGenerator::build(data_, mission));
    }

    const bool remount = stack_ != nullptr;
    unmount();
    for (const missions::MissionFile& file : files) {
        const std::string json = file.to_json();
        write_file(missions::MissionFile::path_of(file.number()), json.data(),
                   json.size());
    }

    retroeng::Log::info(
        "Bake", std::to_string(files.size()) + " mission files generated in " +
                    std::to_string(
                        static_cast<int>(milliseconds_since(clock))) +
                    " ms");
    remove_legacy();
    if (checked_ && checked_->stale.empty()) {
        write_stamp(stamp(checked_->maps));
    }
    if (remount) {
        mount();
    }

    return static_cast<int>(files.size());
}

std::optional<missions::MissionFile> BlockStore::load_mission(int number) {
    const std::string path = missions::MissionFile::path_of(number);
    if (!stack_) {
        return std::nullopt;
    }

    const std::optional<std::vector<std::uint8_t>> bytes =
        stack_->read(path);
    if (!bytes) {
        return std::nullopt;
    }

    try {
        missions::MissionFile file = missions::MissionFile::parse(
            std::string_view(reinterpret_cast<const char*>(bytes->data()),
                             bytes->size()));
        if (file.game() != data_.game() || file.number() != number) {
            retroeng::Log::warn(
                "Bake", path + " is mission " + std::to_string(file.number()) +
                            " of " +
                            missions::MissionFile::game_name(file.game()) +
                            ", not mission " + std::to_string(number) + " of " +
                            missions::MissionFile::game_name(data_.game()) +
                            ": generated instead");
            return std::nullopt;
        }

        return file;
    } catch (const std::exception& error) {
        retroeng::Log::warn("Bake", path + ": " + error.what() +
                                        "; generated instead");
        return std::nullopt;
    }
}

// ---------------------------------------------------------------- mounting

void BlockStore::mount() {
    unmount();
    remove_legacy();

    // Every user mod that opens over this data set's system mod. The other
    // data set's system mod is not a user mod of this one (its missions/MNN.json
    // would shadow this game's): the scan marks both system, and only this
    // one's layers mount.
    std::vector<retroeng::ModEntry> mods = system_mods();
    for (retroeng::ModEntry& mod : mods::scan_mods(
             mods_directory_,
             {system_mod_name(formats::GameKind::SkyNet),
              system_mod_name(formats::GameKind::FutureShock)})) {
        if (mod.kind == retroeng::ModKind::User) {
            mods.push_back(std::move(mod));
        }
    }

    stack_ = retroeng::ModStack::open(mods);
}

std::vector<retroeng::ModEntry> BlockStore::system_mods() const {
    const std::string name = system_mod_name(data_.game());
    std::vector<retroeng::ModEntry> layers;
    const auto add = [&](const std::string& path) {
        retroeng::ModEntry entry;
        entry.name = name;
        entry.kind = retroeng::ModKind::System;
        entry.source = retroeng::ModSource{name, path, {}};
        layers.push_back(std::move(entry));
    };

    if (has_files()) {
        add(folder());
    }
    const std::string hand_made = join(mods_directory_, name);
    if (hand_made != folder() && retroeng::directory_exists(hand_made)) {
        add(hand_made);
    }
    return layers;
}

void BlockStore::unmount() {
    stack_.reset();
    last_.reset();
    last_number_ = -1;
}

// ---------------------------------------------------------------- blocks

std::shared_ptr<const MapBlock> BlockStore::load(int number) {
    if (last_ && last_number_ == number && !layer_mismatch(number, *last_) &&
        !terrain_mismatch(*last_)) {
        return last_;
    }

    if (!stack_) {
        return nullptr;
    }

    const std::optional<std::vector<std::uint8_t>> bytes =
        stack_->read(MapBaker::path_of(number));
    if (!bytes) {
        return nullptr;
    }

    try {
        MapBlock block = MapBlock::read(
            formats::ByteSpan{*bytes},
            [this](const std::string& path)
                -> std::optional<std::vector<std::uint8_t>> {
                return stack_ ? stack_->read(path)
                          : std::nullopt;
            });
        if (const std::optional<std::string> table = table_mismatch(block)) {
            if (refused_.insert(number).second) {
                retroeng::Log::info(
                    "Bake", MapBaker::path_of(number) +
                                " was baked with other " + *table +
                                " than the mod's: built from the raw files");
            }

            return nullptr;
        }

        if (const std::optional<std::string> layer =
                layer_mismatch(number, block)) {
            if (refused_.insert(number).second) {
                retroeng::Log::info("Bake", MapBaker::path_of(number) +
                                                " was not baked with " +
                                                *layer +
                                                ": built from the raw files");
            }

            return nullptr;
        }

        if (const std::optional<std::string> terrain =
                terrain_mismatch(block)) {
            if (refused_.insert(number).second) {
                retroeng::Log::info(
                    "Bake", MapBaker::path_of(number) +
                                " was baked with another " + *terrain +
                                " than the mods': built from the raw files");
            }

            return nullptr;
        }

        last_ = std::make_shared<const MapBlock>(std::move(block));
        last_number_ = number;
        return last_;
    } catch (const std::exception& error) {
        retroeng::Log::warn("Bake", MapBaker::path_of(number) + ": " +
                                        error.what() +
                                        "; built from the raw files");
        return nullptr;
    }
}

std::optional<std::string> BlockStore::layer_mismatch(int number,
                                                      const MapBlock& block) {
    const std::string layer = data_.layer_name(number);
    const std::string name = std::string(BakeInputs::layer_prefix) + layer;
    BakeInputs inputs(data_, play_tables_ ? *play_tables_ : BakeTables::current());
    const std::string now = inputs.md5_of(name);

    std::vector<const BlockInput*> baked;
    for (const BlockInput& input : block.inputs) {
        if (input.name.compare(0, std::char_traits<char>::length(
                                      BakeInputs::layer_prefix),
                               BakeInputs::layer_prefix) == 0) {
            baked.push_back(&input);
        }
    }

    if (now.empty()) {
        return baked.empty() ? std::nullopt
                             : std::optional<std::string>("no layer");
    }

    if (baked.size() == 1 && baked[0]->name == name &&
        baked[0]->md5 == now) {
        return std::nullopt;
    }

    return mods::MapLayer::path_of(layer);
}

std::optional<std::string> BlockStore::terrain_mismatch(
    const MapBlock& block) {
    std::vector<const BlockInput*> baked;
    for (const BlockInput& input : block.inputs) {
        if (mods::MapTerrains::map_of(input.name) >= 0) {
            baked.push_back(&input);
        }
    }
    if (baked.empty()) {
        return std::nullopt;
    }

    BakeInputs inputs(data_, play_tables_ ? *play_tables_ : BakeTables::current());
    for (const BlockInput* input : baked) {
        if (inputs.md5_of(input->name) != input->md5) {
            return input->name;
        }
    }

    return std::nullopt;
}

std::optional<std::string> BlockStore::table_mismatch(const MapBlock& block) {
    const BakeTables tables =
        play_tables_ ? *play_tables_ : BakeTables::current();
    if (!table_cache_valid_ ||
        table_cache_mods_.get() != tables.mods.get()) {
        table_cache_valid_ = true;
        table_cache_mods_ = tables.mods;
        table_md5_.clear();
    }

    const std::size_t prefix = std::char_traits<char>::length(
        BakeInputs::table_prefix);
    for (const BlockInput& input : block.inputs) {
        if (input.name.compare(0, prefix, BakeInputs::table_prefix) != 0) {
            continue;
        }

        auto found = table_md5_.find(input.name);
        if (found == table_md5_.end()) {
            BakeInputs inputs(data_, tables);
            found = table_md5_.emplace(input.name, inputs.md5_of(input.name))
                        .first;
        }

        if (found->second != input.md5) {
            return input.name.substr(prefix);
        }
    }

    return std::nullopt;
}

}  // namespace skynet::baking
