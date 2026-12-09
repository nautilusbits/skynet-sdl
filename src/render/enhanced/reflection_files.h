#pragma once
// Port of SkyNet.Game/Enhanced/ReflectionFiles.cs: a map's captured
// reflection probes (ReflectionProbe) in the user folder's cache, keyed so a
// capture of other data, another look or an older capture is never picked up:
//
//   cache/reflections/<game>/<fingerprint>-v<version>/<look>/MAP.NNN.reprobes
//     e.g. cache/reflections/skynet/cfbd571a1b412888-v1/3f9a0c21d4e5b687/MAP.231.reprobes
//     game:        skynet | shock (BlockStore::system_mod_name)
//     fingerprint: DataVersions::fingerprint of the data's archives
//     version:     capture_version (placement, capture settings, this layout)
//     look:        what the capture saw besides the data: the mods in order,
//                  DETAIL, AMBIENT, SHADOWS
//   file: "SNRP" version count, then each probe's length and its "REPB" bytes
//         (ReflectionProbe::to_bytes), little-endian
//
// A file that does not read is a miss (captured again), never an error.

#include <cstddef>
#include <cstdint>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

#include "retroeng/render/reflection_probe.h"

namespace skynet::formats {
enum class GameKind;
}  // namespace skynet::formats

namespace skynet::enhanced {

/// A probe file that is not one of this version, or does not read.
class ReflectionFilesError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

class ReflectionFiles {
public:
    using Probes = retroeng::render::Reflections::Probes;

    static constexpr const char* folder = "reflections";
    static constexpr const char* extension = ".reprobes";
    /// Bumped when the placement, the capture or this layout changes: every
    /// map captures again.
    static constexpr int capture_version = 1;

    /// The file of a map's probes under `cache`.
    static std::string path_of(const std::string& cache, formats::GameKind game,
                               const std::string& fingerprint,
                               const std::string& look, int map);

    /// A short hash of what the capture saw besides the data, e.g.
    /// "3f9a0c21d4e5b687".
    static std::string look_of(const std::vector<std::string>& mods,
                               const std::string& detail, int ambient,
                               const std::string& shadows);

    /// The probes in `file`; nullopt when it is missing or does not read.
    static std::optional<Probes> read(const std::string& file);

    /// Writes `probes` to `file` (a temporary file, then moved over); false
    /// (logged) when it cannot.
    static bool write(const std::string& file, const Probes& probes);

    /// The probes' bytes: the header, then each probe's length and bytes.
    static std::vector<std::uint8_t> to_bytes(const Probes& probes);

    /// Reads what to_bytes wrote; throws ReflectionFilesError on another file
    /// or version, a count out of range or a probe that does not read.
    static Probes from_bytes(const std::uint8_t* bytes, std::size_t size);
};

}  // namespace skynet::enhanced
