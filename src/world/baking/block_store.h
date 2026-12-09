#pragma once

// Port of SkyNet.Game/Baking/BlockStore.cs: the map blocks and mission files of
// one data set. The system mod is the folder cache/<dataset>/ (folder()):
//
//   cache/skynet/maps/MAP.210.block        a block per map
//   cache/skynet/maps/ground/<key>.ground  the ground layers maps share
//   cache/skynet/missions/M01.json         the mission files
//   cache/skynet.stamp                     the last check's inputs
//
// baked on the player's machine from the player's data; the mods mount over it
// (mods/<dataset>/maps/MAP.NNN.block and user mods win). stale() lists the
// maps whose block is missing or no longer matches the data, bake() bakes them
// into the folder (each file replaced whole, so a bake cut short leaves whole
// files only), mount() mounts it under the mods folder and load() reads a
// block through it. The stamp records the cheap inputs of the last check that
// found every block fresh: while they match, stale() reads no block.
//
// The system mod is always baked from the shipped tables (BakeTables::shipped),
// whatever mod is in effect, so a mod never writes into it and switching mods
// never makes it stale. A block whose table inputs differ from the tables in
// effect (a mod's tables/enemy_types.json moves a robot's model or segments) is
// not used: load() gives null and the level bakes that map in memory with the
// mod's tables.

#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "retroeng/core/mod_catalog.h"
#include "formats/game_data.h"
#include "world/baking/bake_inputs.h"
#include "world/baking/map_block.h"
#include "assets/missions/mission_file.h"
#include "assets/missions/mission_table.h"

namespace retroeng {
class FolderMount;
class ModStack;
class VirtualFileSystem;
}  // namespace retroeng

namespace skynet::baking {

class BlockStore {
public:
    /// The system mod's name for a data set: skynet, or shock for Future Shock.
    static std::string system_mod_name(formats::GameKind game);

    /// `cache_directory` holds the system mod's folder and its stamp.
    BlockStore(std::string mods_directory, std::string cache_directory,
               const formats::GameData& data);
    /// The system mod kept in the mods folder itself.
    BlockStore(std::string mods_directory, const formats::GameData& data);
    ~BlockStore();

    BlockStore(const BlockStore&) = delete;
    BlockStore& operator=(const BlockStore&) = delete;

    /// The mods folder, absolute.
    const std::string& mods_directory() const noexcept { return mods_directory_; }
    /// Where the system mod's folder and its stamp live, absolute.
    const std::string& cache_directory() const noexcept {
        return cache_directory_;
    }
    const formats::GameData& data() const noexcept { return data_; }

    /// The system mod: cache/<dataset>/.
    std::string folder() const;
    /// The stamp of the last check that found every block fresh.
    std::string stamp_path() const;

    /// The tables the levels are played with, which a block's table inputs must
    /// match for load() to give it; nullopt: the tables in effect
    /// (BakeTables::current()).
    const std::optional<BakeTables>& play_tables() const noexcept {
        return play_tables_;
    }
    void set_play_tables(std::optional<BakeTables> tables) {
        play_tables_ = std::move(tables);
    }

    /// The maps whose block in the system mod is missing, unreadable or stale
    /// (its source hash differs from the data's now); every map with `all`.
    /// `only`: the maps to look at (null: every map in the data).
    /// `progress(done, total)`: (0, total) as a full check starts, then after
    /// each map it reads; not called when the stamp matches.
    std::vector<int> stale(bool all = false,
                           const std::vector<int>* only = nullptr,
                           const std::function<void(int, int)>& progress = {});

    /// Deletes what older builds baked the same content into (a ZIP and its
    /// stamp in the cache or the mods folder, a .pak in the mods folder) once
    /// the folder is there. In the mods folder only a ZIP with its stamp
    /// beside it is ours: a lone skynet.zip stays. Never throws.
    void remove_legacy();

    /// Bakes `maps`, each written into the system mod as it is done (the
    /// other files are kept). The mods folder is mounted again after, when it
    /// was. `progress(done, total)` is called as the bake goes. Returns the
    /// maps baked.
    int bake(const std::vector<int>& maps,
             const std::function<void(int, int)>& progress = {});

    /// The missions whose file in the system mod (MissionFile::path_of) is
    /// missing, unreadable or stale (the table row, the generator or a MAP file
    /// it read changed); every mission with `all`.
    std::vector<missions::Mission> stale_missions(bool all = false);

    /// Generates `missions`' files and writes them into the system mod
    /// (everything else is kept). Returns the files written.
    int bake_missions(const std::vector<missions::Mission>& missions);

    /// Mission `number`'s file through the mods (a mod's missions/MNN.json
    /// wins); nullopt when there is none or it is not valid (logged).
    std::optional<missions::MissionFile> load_mission(int number);

    /// Mounts the mods folder: the system mod (locked, lowest:
    /// mods/<dataset>/ over the cache's folder) and every user mod above it (not
    /// the other data set's system mod).
    void mount();

    void unmount();

    /// MAP.<number>'s block through the mods (null: none, or it does not read;
    /// the caller bakes it from the raw files then). The last one read is kept.
    std::shared_ptr<const MapBlock> load(int number);

private:
    /// The last stale(): the maps looked at and those it found stale.
    struct Checked {
        std::vector<int> maps;
        std::vector<int> stale;
    };

    // The file of the system mod at `path` (as in the mods).
    std::string file_of(const std::string& path) const;
    // Whether anything is baked yet.
    bool has_files() const;
    // Writes a file of the system mod whole: beside it first, then renamed.
    void write_file(const std::string& path, const void* data,
                    std::size_t size) const;
    // Deletes the grounds no block uses: `used` are the blocks' just written,
    // `written` those blocks' paths (both lower case).
    void remove_unused_grounds(std::set<std::string> used,
                               const std::set<std::string>& written) const;
    std::string stamp(const std::vector<int>& maps) const;
    bool not_an_input(const std::string& name) const;
    std::optional<std::string> read_stamp() const;
    void write_stamp(const std::string& text) const;
    void stamp_baked(const std::vector<int>& maps,
                     const std::vector<char>& baked);
    // This data set's system mod, lowest first: the cache's folder, then a
    // hand-made mods/<dataset>/ over it (two entries of one name).
    std::vector<retroeng::ModEntry> system_mods() const;

    // The system mod's folder alone; nullptr when nothing is baked.
    std::unique_ptr<retroeng::FolderMount> open_folder() const;
    static bool fresh(retroeng::FolderMount& files, const std::string& path,
                      BakeInputs& inputs);
    static bool fresh_mission(retroeng::FolderMount& files,
                              const formats::GameData& data,
                              const missions::Mission& mission,
                              std::optional<int> next);
    // The ground layer a block uses ("" none, nullopt when it does not read).
    static std::optional<std::string> ground_of(retroeng::FolderMount& files,
                                                const std::string& path);

    /// The layer the block must have been baked with and was not (its file,
    /// "no layer" for a block baked with one that is gone); nullopt when it
    /// matches. An empty layer is no layer.
    std::optional<std::string> layer_mismatch(int number,
                                              const MapBlock& block);

    /// The terrain (WLD.NNN) the block was baked with when the mods give
    /// another one now; nullopt when it matches.
    std::optional<std::string> terrain_mismatch(const MapBlock& block);

    /// The first table the block was baked with that the tables in effect give
    /// another MD5 for (nullopt: none).
    std::optional<std::string> table_mismatch(const MapBlock& block);

    // The system mod's parts (MapBaker, MapGround, MissionFile::path_of).
    static constexpr const char* maps_folder = "maps";
    static constexpr const char* ground_folder = "maps/ground";
    static constexpr const char* missions_folder = "missions";

    std::string mods_directory_;
    std::string cache_directory_;
    const formats::GameData& data_;
    std::optional<Checked> checked_;
    std::optional<BakeTables> play_tables_;

    std::shared_ptr<const retroeng::ModStack> stack_;
    std::shared_ptr<const MapBlock> last_;
    int last_number_ = -1;

    bool table_cache_valid_ = false;
    std::shared_ptr<retroeng::VirtualFileSystem> table_cache_mods_;
    std::map<std::string, std::string> table_md5_;
    std::set<int> refused_;
};

}  // namespace skynet::baking
