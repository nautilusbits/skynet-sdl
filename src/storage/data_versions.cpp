// Port of SkyNet.Game/Storage/DataVersions.cs: the data folder's release
// check and its hash cache (see data_versions.h).

#include "storage/data_versions.h"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <set>
#include <sstream>
#include <system_error>
#include <tuple>
#include <utility>

#include "retroeng/core/sha256.h"
#include "storage/known_data.h"

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <sys/stat.h>
#endif

namespace skynet::storage {

namespace fs = std::filesystem;
using formats::GameKind;

namespace {

/// Archives a release may lack: MDMDHRES.BSA, the 640 x 480 HUD art (the
/// game plays low-res).
const std::set<std::string>& optional_archives() {
    static const std::set<std::string> names{"MDMDHRES.BSA"};
    return names;
}

bool is_optional(const std::string& name) {
    return optional_archives().count(name) > 0;
}

constexpr const char* prefix = "MDMD";
constexpr const char* extension = ".BSA";

#ifdef _WIN32
/// 0001-01-01 to 1601-01-01 (FILETIME's epoch), in ticks.
constexpr std::int64_t filetime_epoch_ticks = 504'911'232'000'000'000LL;
#else
/// .NET ticks: 100 ns a tick.
constexpr std::int64_t ticks_per_second = 10'000'000;
constexpr std::int64_t ns_per_tick = 100;
/// 0001-01-01 to 1970-01-01 (the Unix epoch), in ticks.
constexpr std::int64_t unix_epoch_ticks = 621'355'968'000'000'000LL;
#endif

std::string upper(std::string text) {
    for (char& c : text) {
        c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    }
    return text;
}

bool starts_with(const std::string& text, const std::string& start) {
    return text.compare(0, start.size(), start) == 0;
}

bool ends_with(const std::string& text, const std::string& end) {
    return text.size() >= end.size() &&
           text.compare(text.size() - end.size(), end.size(), end) == 0;
}

std::string game_name(GameKind game) {
    // As C#'s GameKind.ToString(): the cache's lines are the two ports'.
    switch (game) {
    case GameKind::SkyNet:
        return "SkyNet";
    case GameKind::FutureShock:
        return "FutureShock";
    default:
        return "None";
    }
}

/// The hashes already made: one line per archive, `game TAB name TAB size
/// TAB ticks TAB sha256` (no paths: the file may travel with a player's
/// report). One game's entries are read; on save they are replaced by the
/// ones used this run, the other games' lines kept as they were. Bad lines
/// are dropped, and a cache that is too large, unreadable or unwritable only
/// costs a rehash.
class HashCache {
public:
    using Key = std::tuple<std::string, std::int64_t, std::int64_t>;

    static HashCache load(const std::string& file, GameKind game) {
        HashCache cache(game);
        std::error_code error;
        const fs::path path = fs::u8path(file);
        if (!fs::is_regular_file(path, error)) {
            return cache;
        }
        const std::uintmax_t size = fs::file_size(path, error);
        if (error || size > max_file_size) {
            return cache;
        }

        std::ifstream in(path, std::ios::binary);
        std::string line;
        while (std::getline(in, line)) {
            if (!line.empty() && line.back() == '\r') {
                line.pop_back();
            }
            cache.read(line);
        }
        return cache;
    }

    const std::string* find(const Key& key) const {
        const auto it = loaded_.find(key);
        return it == loaded_.end() ? nullptr : &it->second;
    }

    /// A hash used this run: kept on save.
    void use(const Key& key, const std::string& hash) { used_[key] = hash; }

    /// Writes the cache when this game's entries changed (a temporary file,
    /// then moved over).
    void save(const std::string& file) const {
        if (used_ == loaded_) {
            return;
        }

        std::error_code error;
        const fs::path path = fs::absolute(fs::u8path(file), error);
        fs::create_directories(path.parent_path(), error);
        fs::path temp = path;
        temp += ".tmp";
        {
            std::ofstream out(temp, std::ios::binary | std::ios::trunc);
            if (!out) {
                // Not cached: the next start hashes again.
                return;
            }
            for (const std::string& line : other_games_) {
                out << line << '\n';
            }
            for (const auto& [key, hash] : used_) {
                out << game_ << tab << std::get<0>(key) << tab
                    << std::get<1>(key) << tab << std::get<2>(key) << tab
                    << hash << '\n';
            }
            if (!out) {
                return;
            }
        }
        fs::rename(temp, path, error);
        if (error) {
            fs::remove(temp, error);
        }
    }

private:
    static constexpr char tab = '\t';
    static constexpr std::size_t fields = 5;
    static constexpr std::size_t hash_length = 64;
    static constexpr std::uintmax_t max_file_size = 64 * 1024;

    explicit HashCache(GameKind game) : game_(game_name(game)) {}

    // One line: this game's into the lookup, another game's kept for the save.
    void read(const std::string& line) {
        std::vector<std::string> f;
        std::size_t start = 0;
        while (true) {
            const std::size_t at = line.find(tab, start);
            f.push_back(line.substr(start, at - start));
            if (at == std::string::npos) {
                break;
            }
            start = at + 1;
        }

        std::int64_t size = 0;
        std::int64_t ticks = 0;
        if (f.size() != fields || !parse(f[2], size) || !parse(f[3], ticks) ||
            !is_hash(f[4])) {
            return;
        }

        if (f[0] != game_) {
            other_games_.push_back(line);
            return;
        }

        loaded_[Key{f[1], size, ticks}] = f[4];
    }

    static bool parse(const std::string& text, std::int64_t& value) {
        std::istringstream in(text);
        in >> value;
        return !text.empty() && in && in.peek() == EOF;
    }

    // Exactly 64 lower-case hex digits.
    static bool is_hash(const std::string& s) {
        return s.size() == hash_length &&
               std::all_of(s.begin(), s.end(), [](char c) {
                   return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
               });
    }

    std::string game_;
    std::vector<std::string> other_games_;
    std::map<Key, std::string> loaded_;
    std::map<Key, std::string> used_;
};

// One listing of the folder: MDMD*.BSA, upper-case name -> path, sorted by
// name. When two spellings exist the upper-case DOS one wins (as
// GameDataLocator::find_file).
std::map<std::string, std::string> archives(const std::string& dir) {
    std::map<std::string, std::string> found;
    std::error_code error;
    for (fs::directory_iterator it(fs::u8path(dir), error), end;
         !error && it != end; it.increment(error)) {
        if (!it->is_regular_file(error)) {
            continue;
        }

        const std::string file = it->path().filename().u8string();
        const std::string name = upper(file);
        if (!starts_with(name, prefix) || !ends_with(name, extension)) {
            continue;
        }

        if (found.count(name) == 0 || file == name) {
            found[name] = it->path().u8string();
        }
    }
    return found;
}

std::string sha256_of_file(const std::string& path) {
    std::ifstream in(fs::u8path(path), std::ios::binary);
    const std::string bytes((std::istreambuf_iterator<char>(in)),
                            std::istreambuf_iterator<char>());
    return retroeng::sha256_hex(bytes.data(), bytes.size());
}

// One archive's size and hash: the cache's when the file is unchanged, else
// read once.
DataFile fingerprint_of(const std::string& name, const std::string& path,
                        std::int64_t size, HashCache& cache) {
    const HashCache::Key key{name, size, DataVersions::write_ticks(path)};
    std::string hash;
    if (const std::string* cached = cache.find(key)) {
        hash = *cached;
    } else {
        hash = sha256_of_file(path);
    }

    cache.use(key, hash);
    return DataFile{name, size, hash};
}

// Names whose hash differs between the two sets, or that only one has (an
// optional one may be missing).
std::vector<std::string> diff(const std::vector<DataFile>& files,
                              const DataRelease& release) {
    std::map<std::string, std::string> found;
    for (const DataFile& f : files) {
        found[f.name] = f.sha256;
    }
    std::map<std::string, std::string> known;
    for (const DataFile& f : release) {
        known[f.name] = f.sha256;
    }

    std::set<std::string> names;
    for (const auto& entry : found) {
        names.insert(entry.first);
    }
    for (const auto& entry : known) {
        names.insert(entry.first);
    }

    std::vector<std::string> result;
    for (const std::string& n : names) {
        const auto a = found.find(n);
        const auto b = known.find(n);
        if (is_optional(n) && a == found.end()) {
            continue;
        }
        if (a == found.end() || b == known.end() || a->second != b->second) {
            result.push_back(n);
        }
    }
    return result;
}

}  // namespace

DataCheck DataVersions::check(const std::string& dir, GameKind game,
                              const std::string& cache_file) {
    HashCache cache = HashCache::load(cache_file, game);
    DataCheck result;
    result.game = game;
    for (const auto& [name, path] : archives(dir)) {
        std::error_code error;
        const std::uintmax_t length = fs::file_size(fs::u8path(path), error);
        const auto size = static_cast<std::int64_t>(error ? 0 : length);
        const auto counted =
            static_cast<int>(result.files.size() + result.skipped.size());
        if (counted >= max_archives || size > max_archive_size) {
            result.skipped.push_back(name);
            continue;
        }

        result.files.push_back(fingerprint_of(name, path, size, cache));
    }

    cache.save(cache_file);
    std::set<std::string> differ;
    for (const std::string& n : differs(result.files, KnownData::of(game))) {
        differ.insert(n);
    }
    differ.insert(result.skipped.begin(), result.skipped.end());
    result.differs.assign(differ.begin(), differ.end());
    return result;
}

std::string DataVersions::fingerprint(const std::vector<DataFile>& files) {
    std::vector<const DataFile*> kept;
    for (const DataFile& f : files) {
        if (!is_optional(f.name)) {
            kept.push_back(&f);
        }
    }
    std::stable_sort(kept.begin(), kept.end(),
                     [](const DataFile* a, const DataFile* b) {
                         return a->name < b->name;
                     });

    std::string lines;
    for (const DataFile* f : kept) {
        lines += f->name + "\t" + f->sha256 + "\n";
    }
    return retroeng::sha256_hex(lines.data(), lines.size())
        .substr(0, fingerprint_length);
}

std::vector<std::string> DataVersions::differs(
    const std::vector<DataFile>& files,
    const std::vector<DataRelease>& releases) {
    if (releases.empty()) {
        std::vector<std::string> names;
        for (const DataFile& f : files) {
            names.push_back(f.name);
        }
        std::sort(names.begin(), names.end());
        return names;
    }

    // The first release with the fewest differences (as MinBy).
    std::vector<std::string> best = diff(files, releases.front());
    for (std::size_t i = 1; i < releases.size(); ++i) {
        std::vector<std::string> d = diff(files, releases[i]);
        if (d.size() < best.size()) {
            best = std::move(d);
        }
    }
    return best;
}

std::int64_t DataVersions::write_ticks(const std::string& path) {
#ifdef _WIN32
    WIN32_FILE_ATTRIBUTE_DATA attributes{};
    if (!GetFileAttributesExW(fs::u8path(path).c_str(), GetFileExInfoStandard,
                              &attributes)) {
        return -1;
    }
    const std::int64_t filetime =
        (static_cast<std::int64_t>(attributes.ftLastWriteTime.dwHighDateTime)
         << 32) |
        attributes.ftLastWriteTime.dwLowDateTime;
    return filetime + filetime_epoch_ticks;
#else
    struct stat info {};
    if (stat(path.c_str(), &info) != 0) {
        return -1;
    }
    // Apple names the modification time st_mtimespec, the rest st_mtim.
#ifdef __APPLE__
    const timespec& written = info.st_mtimespec;
#else
    const timespec& written = info.st_mtim;
#endif
    return unix_epoch_ticks +
           static_cast<std::int64_t>(written.tv_sec) * ticks_per_second +
           static_cast<std::int64_t>(written.tv_nsec) / ns_per_tick;
#endif
}

}  // namespace skynet::storage
