#pragma once

// Port of SkyNet.Game/Storage/DataVersions.cs: which release a data folder
// holds, by its MDMD*.BSA archives' SHA-256 (issue #20: another Future Shock
// release drew wrong). Hashes are cached per game, name, size and last-write
// time, so a start rehashes only a changed file.
//
//   folder -> MDMD*.BSA -> cached? -- yes -> hash
//                             `- no -> SHA-256 -> cache
//   hashes -> nearest known release -> names that differ (none: known)

#include <cstdint>
#include <string>
#include <vector>

#include "formats/game_data.h"

namespace skynet::storage {

/// One data archive as found: its name (upper case), size and SHA-256
/// (lower-case hex).
struct DataFile {
    std::string name;
    std::int64_t size = 0;
    std::string sha256;

    bool operator==(const DataFile& o) const {
        return name == o.name && size == o.size && sha256 == o.sha256;
    }
};

/// One release: its archives.
using DataRelease = std::vector<DataFile>;

/// A data folder checked against the known releases: its archives and the
/// names that differ from the nearest release (none: a known version).
struct DataCheck {
    formats::GameKind game = formats::GameKind::None;
    std::vector<DataFile> files;
    std::vector<std::string> differs;
    /// Archives not hashed: over max_archive_size or past max_archives. They
    /// count as differing.
    std::vector<std::string> skipped;

    bool known() const { return differs.empty(); }
};

class DataVersions {
public:
    /// The cache file's name in the game's cache folder.
    static constexpr const char* cache_name = "datahash.txt";

    /// The most archives a folder's check looks at (a release has 7 or 8).
    static constexpr int max_archives = 32;

    /// The largest archive hashed (the largest known is about 13 MB).
    static constexpr std::int64_t max_archive_size = 64LL * 1024 * 1024;

    /// The fingerprint's length (hex digits: 64 bits).
    static constexpr int fingerprint_length = 16;

    /// Fingerprints `dir` (hashing only what `cache_file` lacks) and compares
    /// it with `game`'s known releases.
    static DataCheck check(const std::string& dir, formats::GameKind game,
                           const std::string& cache_file);

    /// A short name for the data release `files` hold: the first
    /// fingerprint_length hex digits of the SHA-256 of their names and
    /// hashes, by name, the optional archives left out (one release with or
    /// without them is the same data). Keys what is baked from the data.
    static std::string fingerprint(const std::vector<DataFile>& files);

    /// The names that differ from the release with the fewest differences:
    /// changed, missing or extra, sorted. Every name when no release is known.
    static std::vector<std::string> differs(
        const std::vector<DataFile>& files,
        const std::vector<DataRelease>& releases);

    /// A file's last write time as .NET UTC ticks (100 ns since 0001-01-01),
    /// the cache's stamp (as the C# port writes it); -1 when unreadable.
    static std::int64_t write_ticks(const std::string& path);
};

}  // namespace skynet::storage
