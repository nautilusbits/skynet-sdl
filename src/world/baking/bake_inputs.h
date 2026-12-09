#pragma once

// Port of MapBaker.cs's BakeTables and BakeInputs: where a bake takes its
// shipped tables and layers from, and its reads of the game data by input name,
// each hashed (MD5) once and remembered as used, so a block records exactly
// what it was built from (MapBaker::source_hash_of()).
//
// The inputs: MAP.NNN (map archive, else a mod's maps/MAP.NNN), WLD.NNN (a
// mod's maps/WLD.NNN first), TEXTURE.NNN and HAZE.000 (loose), PALETTE (the
// game palette), TRANSFRM.PRS (MDMDBRIF.BSA), models as MODEL: + file (props:
// MDMDOBJS.BSA, then MDMDENMS.BSA) or ROBOT: + file (robots: MDMDENMS.BSA
// first), a map layer with edits as LAYER: + name, and the part of the enemy
// type table the bake reads as TABLE:enemy_types. Archives open once.

#include <cstdint>
#include <functional>
#include <future>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

#include "retroeng/core/virtual_file_system.h"
#include "formats/ais_data.h"
#include "formats/bytes.h"
#include "formats/map_file.h"
#include "world/baking/block_input.h"

namespace skynet::formats {
class BsaArchive;
class GameData;
}  // namespace skynet::formats

namespace skynet::baking {

class MapGround;

/// What a bake of many maps works out once and every map shares (any
/// thread): each input's bytes and MD5, the enemy types and the ground
/// layers. Every map of a bake reads the same banks, models and tables; the
/// grounds are shared by the maps on one WLD. A value asked for while another
/// thread makes it is waited for, not made twice.
class BakeMemo {
public:
    struct Input {
        std::optional<std::vector<std::uint8_t>> bytes;
        std::string md5;
    };

    std::shared_ptr<const Input> input(const std::string& name,
                                       const std::function<Input()>& read);
    std::shared_ptr<const std::vector<formats::EnemyType>> enemy_types(
        const std::function<std::vector<formats::EnemyType>()>& load);
    std::shared_ptr<const MapGround> ground(
        const std::string& key, const std::function<MapGround()>& build);

private:
    template <typename T>
    using Slots = std::map<std::string, std::shared_future<std::shared_ptr<const T>>>;

    template <typename T>
    std::shared_ptr<const T> once(Slots<T>& slots, const std::string& key,
                                  const std::function<T()>& make);

    std::mutex mutex_;
    Slots<Input> inputs_;
    Slots<std::vector<formats::EnemyType>> enemy_types_;
    Slots<MapGround> grounds_;
};

/// Where the bake takes the shipped tables from: `mods` (the tables in effect,
/// GameTables::mods(), for a block baked in memory at map entry; null: the
/// shipped tables, for the system mod, into which a mod never bakes) and
/// `layers` (the mods whose map layers and terrains the bake applies; null:
/// none).
struct BakeTables {
    std::shared_ptr<retroeng::VirtualFileSystem> mods;
    std::shared_ptr<retroeng::VirtualFileSystem> layers;
    /// Shared by the maps of one bake (BlockStore::bake); null: each map reads
    /// and works out its own.
    std::shared_ptr<BakeMemo> memo;

    /// The tables embedded in the game (the system mod's blocks).
    static BakeTables shipped() { return BakeTables{}; }

    /// The tables and layers in effect (GameTables::mods(), ModContent::files()).
    static BakeTables current();
};

/// The bake's reads of the game data by input name, each hashed once and
/// remembered as used.
class BakeInputs {
public:
    static constexpr const char* palette = "PALETTE";
    static constexpr const char* transfrm = "TRANSFRM.PRS";
    static constexpr const char* model_prefix = "MODEL:";
    static constexpr const char* robot_prefix = "ROBOT:";
    static constexpr const char* table_prefix = "TABLE:";
    /// A map layer with edits (MapLayer): "LAYER:MAP.210".
    static constexpr const char* layer_prefix = "LAYER:";
    // G6: a map's shipped light rows (assets/lights): "LIGHTS:MAP.583".
    static constexpr const char* lights_prefix = "LIGHTS:MAP.";

    /// G6: the input of MAP.<map>'s shipped light rows.
    static std::string lights_of(int map);

    /// The enemy type table's geometry (each type's model and child segments:
    /// what the robots' rest pose is built from; its AI fields do not change a
    /// block): "TABLE:enemy_types".
    static const std::string enemy_types_input();

    BakeInputs(const formats::GameData& data, const BakeTables& tables);

    const BakeTables& tables() const { return tables_; }

    /// The enemy types from tables(), remembered as the input
    /// enemy_types_input().
    std::vector<formats::EnemyType> enemy_types();

    /// The inputs read so far, with their MD5s, in name order.
    std::vector<BlockInput> used() const;

    /// Forgets what was used (the hash cache stays): for the next map.
    void clear_used();

    /// An input's bytes (nullopt when absent), remembered as used.
    std::optional<std::vector<std::uint8_t>> read(const std::string& name);

    /// An input's MD5 now ("" when absent), cached; not marked as used.
    std::string md5_of(const std::string& name);

    /// MAP.<number> with the edits of the layer it plays as
    /// (GameData::layer_name) from tables().layers, the layer remembered as
    /// LAYER: + name when it has edits; `map` itself when there is none or it
    /// is empty. A layer that does not read or fit is logged and left out.
    formats::MapFile with_layer(int number, formats::MapFile map);

private:
    // An input's bytes and MD5: the bake's memo's when it has one.
    std::shared_ptr<const BakeMemo::Input> hashed(const std::string& name);
    std::optional<std::vector<std::uint8_t>> read_raw(const std::string& name);
    std::vector<std::uint8_t> enemy_geometry();
    const std::vector<formats::EnemyType>& load_enemy_types();
    formats::BsaArchive* archive(const std::string& name);

    const formats::GameData& data_;
    BakeTables tables_;
    std::optional<std::vector<formats::EnemyType>> enemy_types_;
    std::map<std::string, std::shared_ptr<formats::BsaArchive>> archives_;
    std::map<std::string, std::string> md5_;
    std::map<std::string, std::string> used_;
};

}  // namespace skynet::baking
