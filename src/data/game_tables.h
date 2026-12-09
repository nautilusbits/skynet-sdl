#pragma once

// Port of SkyNet.Data/GameTables.cs: the tables SkyNET's DOS program keeps in
// its image, as shipped in assets/tables and embedded in this library. A file
// tables/<name>.json in the mounted user mods (set_mods(); folders or ZIPs; the
// highest mod that has the file wins, table by table) replaces the embedded
// one. Each table is parsed once and cached until the mods or the robot
// resolver change.

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "retroeng/core/json.h"
#include "retroeng/core/virtual_file_system.h"
#include "data/table_rows.h"
#include "data/table_schemas.h"
#include "formats/ais_data.h"
#include "formats/game_data.h"

namespace skynet::data {

namespace detail {

/// The file's bytes as text.
inline std::string_view text_of(const std::vector<std::uint8_t>& bytes) {
    if (bytes.empty()) {
        return {};
    }
    return std::string_view(reinterpret_cast<const char*>(bytes.data()),
                            bytes.size());
}

}  // namespace detail

class GameTables {
public:
    /// The robot types over the enemy type table in place of the mounted mods'
    /// robot files (ModRobots): the editor's unsaved robots grid.
    using RobotResolver = std::function<std::vector<formats::EnemyType>(
        const std::vector<formats::EnemyType>&)>;

    /// The user mods' files whose tables/<name>.json replace the embedded
    /// tables; null for none. Setting it drops the parsed tables.
    static void set_mods(std::shared_ptr<retroeng::VirtualFileSystem> mods);
    static std::shared_ptr<retroeng::VirtualFileSystem> mods();

    /// Read for the mounted mods only; null: the mods' robot files. Setting it
    /// drops the parsed tables.
    static void set_robot_resolver(RobotResolver resolver);
    static RobotResolver robot_resolver();

    /// Table `name`'s path in a mod.
    static std::string path_of(std::string_view name);

    /// The embedded table file's bytes (the shipped one, never a mod's); null
    /// when absent.
    static std::optional<std::vector<std::uint8_t>> embedded_bytes(
        std::string_view name);

    /// The shipped enhanced-look materials table's bytes
    /// (assets/materials/<game>.json, embedded); null when absent.
    static std::optional<std::vector<std::uint8_t>> material_bytes(
        formats::GameKind game);

    /// Where table `name` comes from: "mod:tables/name.json" (the highest mod
    /// that has it), or "embedded".
    static std::string source_of(std::string_view name);

    /// Table `name`, from the mounted mods or the embedded copy.
    template <typename T>
    static TableFile<T> load(std::string_view name,
                             const TableSchema<T>& schema) {
        return load(name, schema, mods().get());
    }

    /// Table `name`: the embedded copy with the tables/name.json of `mods` laid
    /// over it (layer()).
    template <typename T>
    static TableFile<T> load(std::string_view name,
                             const TableSchema<T>& schema,
                             retroeng::VirtualFileSystem* mods) {
        const std::optional<std::vector<std::uint8_t>> bytes =
            embedded_bytes(name);
        if (!bytes) {
            throw std::runtime_error("Table " + std::string(name) +
                                     " is not embedded");
        }
        TableFile<T> under = parsed<std::vector<std::uint8_t>, TableFile<T>>(
            name, "embedded", *bytes,
            [&schema](const std::vector<std::uint8_t>& data) {
                return schema.read(
                    retroeng::JsonItem::parse(detail::text_of(data)));
            });
        return layer(name, schema, std::move(under), mods);
    }

    /// `under` with each mod's tables/name.json laid over it in load order
    /// (TableSchema::apply(): a keyed table takes a mod's rows by key, so two
    /// mods can change different rows). A file that does not read throws
    /// std::runtime_error naming the table, the mod and the file; the highest
    /// mod's is reported first.
    template <typename T>
    static TableFile<T> layer(std::string_view name,
                              const TableSchema<T>& schema, TableFile<T> under,
                              retroeng::VirtualFileSystem* mods) {
        std::vector<std::pair<std::string, retroeng::JsonItem>> files;
        for (const ModFile& file : mod_files(name, mods)) {
            files.emplace_back(
                file.label,
                parsed<std::vector<std::uint8_t>, retroeng::JsonItem>(
                    name, file.label, file.bytes,
                    [](const std::vector<std::uint8_t>& data) {
                        return retroeng::JsonItem::parse(
                            detail::text_of(data));
                    }));
        }

        for (auto it = files.rbegin(); it != files.rend(); ++it) {
            under = parsed<retroeng::JsonItem, TableFile<T>>(
                name, it->first, it->second,
                [&schema, &under](const retroeng::JsonItem& file) {
                    return schema.apply(under, file);
                });
        }
        return under;
    }

    static std::shared_ptr<const std::vector<AmmoRow>> ammo();
    static std::shared_ptr<const std::vector<WeaponRow>> weapons();
    static std::shared_ptr<const std::vector<PoolRow>> pools();
    static std::shared_ptr<const StartLists> start_lists();
    static std::shared_ptr<const std::vector<PieceRow>> pieces();
    static std::shared_ptr<const std::vector<DestructionRow>> destruction();
    static std::shared_ptr<const std::vector<DropListRow>> drop_lists();
    static std::shared_ptr<const LocationTable> locations();
    static std::shared_ptr<const MissionEnemies> mission_enemies();

    /// The enemy type table of `mods` with their robot files (ModRobots)
    /// applied: row i is type i.
    static std::vector<formats::EnemyType> enemy_types(
        retroeng::VirtualFileSystem* mods);

    /// The enemy AI data: the type table (with the mods' robots), the AIS ops
    /// and animation blocks its scripts reach, and the ammo types.
    static std::shared_ptr<const formats::AisData> ais();

    /// The ammo family as AisData numbers it: 0 hitscan, 1 gravity, 2 bolt.
    static int family_number(std::string_view family);

private:
    struct ModFile {
        std::string label;
        std::vector<std::uint8_t> bytes;
    };

    /// The mods and the tables parsed from them, swapped as one: a worker
    /// reading a table while the mods change caches it in the snapshot it read
    /// from, never in the new one.
    struct Source {
        std::shared_ptr<retroeng::VirtualFileSystem> mods;
        std::mutex cache_mutex;
        std::map<std::string, std::shared_ptr<const void>> cache;
    };

    static std::mutex& source_mutex();
    static std::shared_ptr<Source>& source_ref();
    static RobotResolver& robot_ref();

    static std::shared_ptr<Source> source();

    // The mod files of table name, highest mod first, read now.
    static std::vector<ModFile> mod_files(
        std::string_view name, const retroeng::VirtualFileSystem* mods);

    // The robot files of mods over table; the resolver's rows instead when
    // mods are the mounted ones.
    static std::vector<formats::EnemyType> robots(
        const std::vector<formats::EnemyType>& table,
        retroeng::VirtualFileSystem* mods);

    template <typename T, typename LoadFn>
    static std::shared_ptr<const T> get(std::string_view name,
                                        LoadFn loader) {
        const std::shared_ptr<Source> snapshot = source();
        {
            std::lock_guard<std::mutex> lock(snapshot->cache_mutex);
            const auto found = snapshot->cache.find(std::string(name));
            if (found != snapshot->cache.end()) {
                return std::static_pointer_cast<const T>(found->second);
            }
        }
        const std::shared_ptr<const T> value = loader(snapshot->mods.get());
        {
            std::lock_guard<std::mutex> lock(snapshot->cache_mutex);
            const auto inserted =
                snapshot->cache.emplace(std::string(name), value);
            if (!inserted.second) {
                return std::static_pointer_cast<const T>(inserted.first->second);
            }
        }
        return value;
    }

    // read over the input, its JSON errors said with the table and the file.
    template <typename TIn, typename TOut, typename ReadFn>
    static TOut parsed(std::string_view name, std::string_view label,
                       const TIn& input, ReadFn read) {
        try {
            return read(input);
        } catch (const retroeng::JsonDataException& error) {
            throw std::runtime_error("Table " + std::string(name) + " (" +
                                     std::string(label) + "): " +
                                     error.what());
        }
    }
};

}  // namespace skynet::data
