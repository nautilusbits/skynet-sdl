#pragma once

// Port of SkyNet.Data/TableSchemas.cs: how one table file reads from and writes
// to JSON: the header (TableFile) and its rows, keys in camelCase in the
// records' declaration order, enums by name, nullable fields written as null.
// Every key must be present when read; unknown keys are ignored. A merge lays a
// mod's rows over the table under it (apply()); without one the mod's rows
// replace the table whole.

#include <functional>
#include <string>
#include <vector>

#include "retroeng/core/json.h"
#include "data/table_rows.h"
#include "formats/ais_data.h"

namespace skynet::data {

template <typename T>
class TableSchema {
public:
    using ReadFn = std::function<T(const retroeng::JsonItem&)>;
    using WriteFn = std::function<retroeng::JsonItem(const T&)>;
    using MergeFn = std::function<T(const T&, const T&)>;

    TableSchema(ReadFn read, WriteFn write)
        : read_(std::move(read)), write_(std::move(write)) {}
    TableSchema(ReadFn read, WriteFn write, MergeFn merge)
        : read_(std::move(read)),
          write_(std::move(write)),
          merge_(std::move(merge)) {}

    TableFile<T> read(const retroeng::JsonItem& file) const {
        TableFile<T> result;
        result.table = file.member("table").as_string();
        result.address = file.member("address").as_string();
        result.source = file.member("source").as_string();
        result.source_md5 = file.member("sourceMd5").as_string();
        result.tool = file.member("tool").as_string();
        result.rows = read_(file.member("rows"));
        return result;
    }

    /// `under` with a mod file's rows laid over it: a keyed table replaces the
    /// rows of the keys the file gives and adds new keys after the last; any
    /// other replaces the rows whole. The header stays `under`'s (a mod file
    /// needs only "rows").
    TableFile<T> apply(const TableFile<T>& under,
                       const retroeng::JsonItem& file) const {
        T rows = read_(file.member("rows"));
        TableFile<T> result = under;
        result.rows = merge_ ? merge_(under.rows, rows) : std::move(rows);
        return result;
    }

    retroeng::JsonItem write(const TableFile<T>& file) const {
        retroeng::JsonItem result = retroeng::JsonItem::new_object();
        result.add("table", file.table);
        result.add("address", file.address);
        result.add("source", file.source);
        result.add("sourceMd5", file.source_md5);
        result.add("tool", file.tool);
        result.add("rows", write_(file.rows));
        return result;
    }

private:
    ReadFn read_;
    WriteFn write_;
    MergeFn merge_;
};

/// The schema of each table file (table_names).
namespace table_schemas {

const TableSchema<std::vector<AmmoRow>>& ammo();
const TableSchema<std::vector<WeaponRow>>& weapons();
const TableSchema<std::vector<PoolRow>>& pools();
const TableSchema<StartLists>& start_lists();
const TableSchema<std::vector<PieceRow>>& pieces();
const TableSchema<std::vector<DestructionRow>>& destruction();
const TableSchema<std::vector<DropListRow>>& drop_lists();
const TableSchema<LocationTable>& locations();
const TableSchema<MissionEnemies>& mission_enemies();
const TableSchema<std::vector<formats::AisOp>>& ais_ops();
const TableSchema<std::vector<formats::AisAnimBlock>>& ais_anims();
const TableSchema<std::vector<ItemRow>>& items();
const TableSchema<std::vector<DifficultyRow>>& difficulty();
const TableSchema<std::vector<SpriteModelRow>>& sprite_models();
const TableSchema<std::vector<SoundEventRow>>& sounds();
const TableSchema<std::vector<EffectRow>>& effects();
const TableSchema<std::vector<SkyRow>>& skies();
const TableSchema<std::vector<NightSkyRow>>& night_skies();
const TableSchema<std::vector<formats::EnemyType>>& enemy_types();

/// The DIFFICULTY settings' names in the difficulty table, LOW to HIGH.
const std::vector<std::string>& levels();

/// A JSON number of `value` (the shortest text that reads back the same).
retroeng::JsonItem number(double value);

/// The text of `value` that number() builds from.
std::string format_number(double value);

}  // namespace table_schemas

}  // namespace skynet::data
