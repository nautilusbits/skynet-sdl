#pragma once
// Port of SkyNet.Game/Enhanced/IrradianceFiles.cs: a map's baked irradiance
// volume (IrradianceVolume) in the user folder's cache, baked on the player's
// device at the map's first ENHANCED load (IrradianceJob) or by
// --bake-irradiance, keyed so a bake of other data, an older bake or an edited
// map is never picked up; one file a map (a new bake of it replaces the
// others):
//
//   cache/lighting/<game>/MAP.NNN/<key>.reiv
//     e.g. cache/lighting/skynet/MAP.231/9c41d07a5e2b8f13.reiv
//     game: skynet | shock (BlockStore::system_mod_name)
//     key:  SHA-256 of the data fingerprint (DataVersions::fingerprint),
//           bake_version and the map's block (map_hash_of), first 16 hex
//           digits
//   file: IrradianceVolume::to_bytes: a 36-byte header (sizes x, y, z at 24)
//         and 25 bytes a probe
//
// None found, or one that does not read: a miss (baked again), never an error.

#include <memory>
#include <string>

#include "retroeng/render/irradiance_volume.h"

namespace skynet::formats {
enum class GameKind;
}  // namespace skynet::formats

namespace skynet::baking {
class MapBlock;
}  // namespace skynet::baking

namespace skynet::enhanced {

class IrradianceFiles {
public:
    static constexpr const char* folder = "lighting";
    static constexpr const char* extension = ".reiv";
    /// Bumped when the bake's input (IrradianceScene) or its light changes:
    /// every map bakes again.
    static constexpr int bake_version = 4;

    /// The key of a map's volume: its data, the bake's version and the map's
    /// block.
    static std::string key_of(const std::string& fingerprint,
                              const std::string& map_hash);

    /// A hash of the map's baked block (geometry, lamps, inputs): an edited
    /// map gets another.
    static std::string map_hash_of(const baking::MapBlock& block);

    /// The volume's file under `cache`.
    static std::string path_of(const std::string& cache, formats::GameKind game,
                               const std::string& key, int map);

    /// The volume in `file`; null when it is missing or does not read
    /// (logged): a size that does not match its probes, out of memory
    /// included.
    static std::shared_ptr<const retroeng::render::IrradianceVolume> read(
        const std::string& file);

    /// Writes `volume` to `file` (a temporary file, then moved over) and drops
    /// the map's bakes under other keys; false (logged) when it cannot.
    static bool write(const retroeng::render::IrradianceVolume& volume,
                      const std::string& file);

    /// Deletes the legacy lighting/ folder of builds before the cache (test
    /// bakes) from `user_folder`, when it holds bakes only; true when it went.
    static bool remove_legacy(const std::string& user_folder);
};

}  // namespace skynet::enhanced
