#include "editor/robot_table_source.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#include "retroeng/core/json.h"
#include "retroeng/core/mounts.h"
#include "retroeng/core/stream.h"
#include "retroeng/core/vfs_path.h"
#include "retroeng/core/virtual_file_system.h"
#include "data/mod_robots.h"
#include "data/table_rows.h"
#include "data/table_schemas.h"
#include "editor/table_hints.h"

namespace skynet::editor {

namespace {

using retroeng::JsonItem;
using retroeng::JsonKind;
using retroeng::VfsMountInfo;

constexpr const char* comment = "comment";
constexpr const char* model_key = "model";
constexpr const char* base_key = "base";

/// Record dword +0x18: the stand height ModRobots sets from "stand".
constexpr std::size_t stand_height = 6;

/// The AI states a combo names (docs/formats/ais.md); others show as their
/// number.
struct StateName {
    int state;
    const char* name;
};

constexpr StateName state_names[] = {
    {2, "turret"}, {6, "hover"},  {7, "walker"},  {8, "head"},
    {9, "flyer"},  {10, "machine"}, {11, "path"}, {13, "tank"},
};

bool ends_with_json(std::string_view path) {
    constexpr std::string_view suffix = ".json";
    if (path.size() < suffix.size()) {
        return false;
    }
    return retroeng::vfs_path::equals_ignore_case(
        path.substr(path.size() - suffix.size()), suffix);
}

std::string_view text_of(const std::vector<std::uint8_t>& bytes) {
    if (bytes.empty()) {
        return {};
    }
    return std::string_view(reinterpret_cast<const char*>(bytes.data()),
                            bytes.size());
}

long long whole(const CellValue& value) {
    if (const long long* number = std::get_if<long long>(&value)) {
        return *number;
    }
    if (const double* real = std::get_if<double>(&value)) {
        return static_cast<long long>(*real);
    }
    return 0;
}

std::string file_name_of(const std::string& path) {
    return std::filesystem::path(path).filename().string();
}

std::string new_file_name(int type) {
    char name[32];
    std::snprintf(name, sizeof name, "type-%03d.json", type);
    return name;
}

/// Files in memory, for check() and resolver().
class MemoryMount final : public retroeng::VfsMount {
public:
    using Files = std::unordered_map<std::string, std::string,
                                     retroeng::vfs_path::Hash,
                                     retroeng::VfsPathEqual>;

    MemoryMount(std::string source, Files files)
        : source_(std::move(source)), files_(std::move(files)) {}

    const std::string& source() const override { return source_; }

    bool exists(std::string_view path) const override {
        return files_.find(std::string(path)) != files_.end();
    }

    std::unique_ptr<retroeng::InputStream> try_open(
        std::string_view path) override {
        const auto found = files_.find(std::string(path));
        if (found == files_.end()) {
            return nullptr;
        }
        return std::make_unique<retroeng::MemoryInputStream>(
            std::vector<std::uint8_t>(found->second.begin(),
                                      found->second.end()));
    }

    std::optional<std::vector<std::uint8_t>> try_read_all_bytes(
        std::string_view path) override {
        const auto found = files_.find(std::string(path));
        if (found == files_.end()) {
            return std::nullopt;
        }
        return std::vector<std::uint8_t>(found->second.begin(),
                                         found->second.end());
    }

    std::vector<std::string> enumerate(std::string_view prefix) const override {
        std::vector<std::string> paths;
        for (const auto& entry : files_) {
            if (retroeng::vfs_path::has_prefix(entry.first, prefix)) {
                paths.push_back(entry.first);
            }
        }
        std::sort(paths.begin(), paths.end());
        return paths;
    }

private:
    std::string source_;
    Files files_;
};

std::vector<formats::EnemyType> apply_files(
    const std::vector<formats::EnemyType>& table_rows,
    const MemoryMount::Files& files, const std::string& name) {
    retroeng::VirtualFileSystem vfs;
    vfs.mount(std::make_shared<MemoryMount>(name, files), 0, name);
    return data::ModRobots::apply(table_rows, &vfs);
}

}  // namespace

std::string RobotTableSource::state_name(int state) {
    for (const StateName& known : state_names) {
        if (known.state == state) {
            return known.name;
        }
    }
    return "state " + std::to_string(state);
}

RobotTableSource::RobotTableSource(std::vector<std::string> models,
                                   std::vector<std::string> sounds)
    : name_(table_name), columns_(make_columns(models, sounds)) {}

std::vector<GridColumn> RobotTableSource::make_columns(
    const std::vector<std::string>& models,
    const std::vector<std::string>& sounds) {
    std::vector<GridColumn> columns;
    for (const std::string& key : data::ModRobots::keys()) {
        if (key == "type") {
            columns.push_back(GridColumn(key, CellKind::Int, {}, true));
        } else if (key == model_key) {
            std::vector<GridChoice> choices;
            choices.reserve(models.size());
            for (const std::string& model : models) {
                choices.push_back(GridChoice{model, model});
            }
            columns.push_back(GridColumn(key, CellKind::Choice,
                                         std::move(choices)));
        } else if (key == "look" || key == comment) {
            columns.push_back(GridColumn(key, CellKind::Text));
        } else if (key == "state") {
            std::vector<GridChoice> choices;
            for (const StateName& state : state_names) {
                choices.push_back(GridChoice{
                    static_cast<long long>(state.state),
                    std::to_string(state.state) + " " + state.name});
            }
            columns.push_back(GridColumn(key, CellKind::Choice,
                                         std::move(choices)));
        } else if (key == "engineSound") {
            columns.push_back(GridColumn(key, CellKind::Choice,
                                         TableHints::sound_choices(sounds)));
        } else {
            columns.push_back(GridColumn(key, CellKind::Int));
        }
    }
    return columns;
}

int RobotTableSource::col(std::string_view key) {
    const std::vector<std::string>& keys = data::ModRobots::keys();
    for (std::size_t i = 0; i < keys.size(); ++i) {
        if (keys[i] == key) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

std::string RobotTableSource::path_of(const std::string& folder) const {
    // The types go into robots/, one file each; there is no single table file.
    return detail::combine_path(folder, data::ModRobots::folder);
}

LoadedTable RobotTableSource::load(
    retroeng::VirtualFileSystem* under,
    const std::optional<std::string>& folder) const {
    table_ = data::GameTables::load(
                 data::table_names::enemy_types,
                 data::table_schemas::enemy_types(), under)
                 .rows;
    own_.clear();
    under_files_.clear();
    std::map<int, Row> rows;
    for (int i = 0; i < static_cast<int>(table_.size()); ++i) {
        rows[i] = flat(table_[static_cast<std::size_t>(i)]);
    }

    // The mods under the save mod, highest first: a file name a higher mod has
    // hides the lower's.
    std::set<std::string, retroeng::VfsPathEqual> seen;
    if (under != nullptr) {
        for (const std::shared_ptr<VfsMountInfo>& mount : under->mounts()) {
            for (const std::string& path :
                 mount->mount->enumerate(data::ModRobots::folder)) {
                if (!ends_with_json(path) || !seen.insert(path).second) {
                    continue;
                }
                const std::optional<std::vector<std::uint8_t>> bytes =
                    mount->mount->try_read_all_bytes(path);
                if (!bytes) {
                    continue;
                }
                over(rows, text_of(*bytes), mount->name + ":" + path,
                     file_name_of(path), under_files_);
            }
        }
    }

    LoadedTable loaded;
    loaded.base.reserve(rows.size());
    for (const auto& entry : rows) {
        loaded.base.push_back(entry.second);
    }

    if (folder) {
        const std::string dir =
            detail::combine_path(*folder, data::ModRobots::folder);
        std::vector<std::string> files;
        std::error_code code;
        for (const std::filesystem::directory_entry& entry :
             std::filesystem::directory_iterator(std::filesystem::path(dir),
                                                 code)) {
            if (!entry.is_regular_file(code)) {
                continue;
            }
            const std::string name = entry.path().filename().string();
            if (ends_with_json(name)) {
                files.push_back(entry.path().string());
            }
        }
        std::sort(files.begin(), files.end());
        for (const std::string& file : files) {
            over(rows, detail::read_text_file(file), file, file_name_of(file),
                 own_);
        }
    }

    loaded.rows.reserve(rows.size());
    for (const auto& entry : rows) {
        loaded.rows.push_back(entry.second);
    }
    return loaded;
}

void RobotTableSource::over(std::map<int, Row>& rows, std::string_view bytes,
                            const std::string& label,
                            const std::string& file_name,
                            std::map<int, std::string>& files) const {
    try {
        const JsonItem parsed = JsonItem::parse(bytes);
        const JsonItem& file = parsed.as_object();
        const int type = file.member("type").as_int(0, data::ModRobots::max_type);
        int base_index = 0;
        if (const JsonItem* given = file.opt(base_key)) {
            base_index =
                given->as_int(0, static_cast<int>(table_.size()) - 1);
        } else if (type < static_cast<int>(table_.size())) {
            base_index = type;
        } else {
            throw file.error("a new type needs \"base\"");
        }

        Row row = flat(table_[static_cast<std::size_t>(base_index)]);
        row[static_cast<std::size_t>(col("type"))] =
            static_cast<long long>(type);
        for (const retroeng::JsonMember& member : file.members()) {
            const int index = col(member.first);
            if (index < 0 || member.second->is_null() ||
                member.first == "type") {
                continue;
            }
            const bool text =
                columns_[static_cast<std::size_t>(index)].kind ==
                    CellKind::Text ||
                member.second->kind() == JsonKind::String;
            row[static_cast<std::size_t>(index)] = TableGrid::cell_of(
                *member.second, text ? CellKind::Text : CellKind::Int);
        }

        rows[type] = std::move(row);
        files[type] = file_name;
    } catch (const retroeng::JsonDataException& e) {
        throw std::runtime_error("Robot " + label + ": " + e.what());
    }
}

Row RobotTableSource::flat(const formats::EnemyType& type) const {
    const formats::AisFire fire = type.fire.value_or(formats::AisFire{});
    Row row(columns_.size());
    const auto put = [&row](int column, CellValue value) {
        row[static_cast<std::size_t>(column)] = std::move(value);
    };
    const auto number = [](int value) { return CellValue{static_cast<long long>(value)}; };
    const auto optional = [](const std::optional<int>& value) {
        return value ? CellValue{static_cast<long long>(*value)} : CellValue{};
    };

    put(col("type"), number(type.index));
    put(col(base_key), number(type.index));
    put(col(model_key), CellValue{type.model_file});
    put(col("look"), CellValue{type.look});
    put(col("state"), number(type.state));
    put(col("hitPoints"), number(type.hit_points));
    put(col("speed"), optional(type.speed));
    put(col("near"), optional(type.near));
    put(col("turn"), optional(type.turn));
    put(col("axis"), optional(type.axis));
    put(col("angleMin"), optional(type.angle_min));
    put(col("angleMax"), optional(type.angle_max));
    put(col("range"), optional(type.range));
    put(col("altitude"), optional(type.altitude));
    put(col("verticalAccel"), optional(type.vertical_accel));
    put(col("avoidRadius"), optional(type.avoid_radius));
    put(col("forwardSpeed"), optional(type.forward_speed));
    put(col("stand"),
        number(type.record.size() > stand_height
                   ? static_cast<int>(type.record[stand_height])
                   : 0));
    put(col("fireAmmo"), number(fire.ammo));
    put(col("fireRate"), number(fire.rate));
    put(col("fireRange"), number(fire.range));
    put(col("fireSpeed"), number(fire.speed));
    put(col("fireMuzzleX"), number(fire.muzzle_x));
    put(col("fireMuzzleY"), number(fire.muzzle_y));
    put(col("fireMuzzleZ"), number(fire.muzzle_z));
    put(col("fireAimGate"), number(fire.aim_gate));
    put(col("script"), number(type.index));
    put(col("segments"), number(type.index));
    put(col("death"), number(type.index));
    put(col("engineSound"), optional(type.engine_sound));
    put(col(comment), CellValue{std::string()});
    return row;
}

std::vector<std::string> RobotTableSource::save(
    const std::string& folder, const std::vector<Row>& base_rows,
    const std::vector<Row>& rows) const {
    std::map<std::string, const Row*, std::less<>> base;
    for (const Row& row : base_rows) {
        base.emplace(TableGrid::key_of(row), &row);
    }
    const std::string dir =
        detail::combine_path(folder, data::ModRobots::folder);

    std::vector<std::pair<std::string, std::optional<std::string>>> writes;
    for (const Row& row : rows) {
        const int type = static_cast<int>(whole(row.at(0)));
        const auto found = base.find(TableGrid::key_of(row));
        const bool changed =
            found == base.end() || !detail::same_row(*found->second, row);
        if (changed) {
            // The save mod's file for the type, else the lower mod's (the same
            // name hides it), else a new one.
            std::string name;
            const auto own = own_.find(type);
            const auto lower = under_files_.find(type);
            if (own != own_.end()) {
                name = own->second;
            } else if (lower != under_files_.end()) {
                name = lower->second;
            } else {
                name = new_file_name(type);
            }
            writes.emplace_back(name, write(row));
        } else if (const auto stale = own_.find(type); stale != own_.end()) {
            writes.emplace_back(stale->second, std::nullopt);
        }
    }

    // A saved row since taken out of the grid (a new type reverted).
    std::set<int> kept;
    for (const Row& row : rows) {
        kept.insert(static_cast<int>(whole(row.at(0))));
    }
    for (const auto& entry : own_) {
        if (kept.find(entry.first) == kept.end()) {
            writes.emplace_back(entry.second, std::nullopt);
        }
    }

    // What the game would read: the save mod's robot files as they will be,
    // over the table.
    check(writes);
    std::vector<std::string> done;
    for (const auto& write_entry : writes) {
        const std::string path =
            detail::combine_path(dir, write_entry.first);
        if (!write_entry.second) {
            detail::remove_file(path);
            done.push_back(std::string(data::ModRobots::folder) +
                           write_entry.first + " (removed)");
            continue;
        }

        detail::create_parent_directory(path);
        detail::write_text_file(path, *write_entry.second);
        done.push_back(std::string(data::ModRobots::folder) +
                       write_entry.first);
    }
    return done;
}

void RobotTableSource::check(
    const std::vector<std::pair<std::string, std::optional<std::string>>>&
        writes) const {
    MemoryMount::Files files;
    for (const auto& write_entry : writes) {
        if (!write_entry.second) {
            continue;
        }
        const std::string path = retroeng::vfs_path::normalize(
            std::string(data::ModRobots::folder) + write_entry.first);
        if (!files.emplace(path, *write_entry.second).second) {
            throw std::runtime_error("Robot " + write_entry.first +
                                     ": written twice");
        }
    }
    apply_files(table_, files, "save");
}

data::GameTables::RobotResolver RobotTableSource::resolver(
    const std::vector<Row>& rows) const {
    MemoryMount::Files files;
    for (const Row& row : rows) {
        const int type = static_cast<int>(whole(row.at(0)));
        if (type < static_cast<int>(table_.size()) &&
            detail::same_row(
                row, flat(table_[static_cast<std::size_t>(type)]))) {
            continue;
        }
        files[retroeng::vfs_path::normalize(
            std::string(data::ModRobots::folder) + new_file_name(type))] =
            write(row);
    }

    // A row that does not read throws here, not where the game asks.
    const std::vector<formats::EnemyType> table_rows = table_;
    apply_files(table_rows, files, "unsaved");
    return [files](const std::vector<formats::EnemyType>& types) {
        return apply_files(types, files, "unsaved");
    };
}

std::string RobotTableSource::write(const Row& row) const {
    const long long type = whole(row.at(0));
    const int base_index =
        static_cast<int>(whole(row[static_cast<std::size_t>(col(base_key))]));
    const Row base_row =
        flat(table_.at(static_cast<std::size_t>(base_index)));
    std::string text = "{ \"type\": " + std::to_string(type);
    if (base_index != type) {
        text += ", \"base\": " + std::to_string(base_index);
    }

    for (std::size_t c = 0; c < columns_.size(); ++c) {
        const std::string& key = columns_[c].key;
        const std::string* comment_text = std::get_if<std::string>(&row[c]);
        if (key == "type" || key == base_key ||
            TableGrid::same(row[c], base_row[c]) ||
            (key == comment && comment_text != nullptr &&
             comment_text->empty())) {
            continue;
        }
        text += ", \"" + key + "\": " + TableGrid::json_of(row[c]).to_string();
    }

    text += " }\n";
    return text;
}

std::optional<Row> RobotTableSource::new_row(
    const Row& from, const std::vector<Row>& rows) const {
    int type = static_cast<int>(table_.size());
    for (const Row& row : rows) {
        type = std::max(type, static_cast<int>(whole(row.at(0))) + 1);
    }
    if (type > data::ModRobots::max_type) {
        return std::nullopt;
    }

    Row row = from;
    row.at(0) = static_cast<long long>(type);
    return row;
}

}  // namespace skynet::editor
