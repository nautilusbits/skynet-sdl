#include "data/mod_robots.h"

#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "retroeng/core/file_io.h"
#include "retroeng/core/json.h"

namespace skynet::data {

namespace {

using retroeng::JsonItem;

// Record dword +0x10 (death spec) and +0x18 (stand height).
constexpr std::size_t death_spec = 4;
constexpr std::size_t stand_height = 6;

std::string lower_ascii(std::string text) {
    for (char& c : text) {
        if (c >= 'A' && c <= 'Z') {
            c = static_cast<char>(c - 'A' + 'a');
        }
    }
    return text;
}

bool ends_with_json(std::string_view path) {
    constexpr std::string_view suffix = ".json";
    if (path.size() < suffix.size()) {
        return false;
    }
    bool same = true;
    for (std::size_t i = 0; i < suffix.size(); ++i) {
        char c = path[path.size() - suffix.size() + i];
        if (c >= 'A' && c <= 'Z') {
            c = static_cast<char>(c - 'A' + 'a');
        }
        if (c != suffix[i]) {
            same = false;
            break;
        }
    }
    return same;
}

std::string_view text_of(const std::vector<std::uint8_t>& bytes) {
    if (bytes.empty()) {
        return {};
    }
    return std::string_view(reinterpret_cast<const char*>(bytes.data()),
                            bytes.size());
}

/// The key's number when it is given (not absent, not JSON null).
std::optional<int> optional_int(const JsonItem& object, std::string_view key) {
    const JsonItem* value = object.opt(key);
    return value != nullptr ? std::optional<int>(value->as_int()) : std::nullopt;
}

/// The key's number when given, `now` otherwise.
int field(const JsonItem& object, std::string_view key, int now) {
    const std::optional<int> value = optional_int(object, key);
    return value ? *value : now;
}

std::optional<int> field_optional(const JsonItem& object, std::string_view key,
                                  const std::optional<int>& now) {
    const std::optional<int> value = optional_int(object, key);
    return value ? value : now;
}

/// The type a key names by id; null when the key is left out.
const formats::EnemyType* row_of(const JsonItem& file, std::string_view key,
                                 const std::vector<formats::EnemyType>& table) {
    const JsonItem* value = file.opt(key);
    if (value == nullptr) {
        return nullptr;
    }
    const int index =
        value->as_int(0, static_cast<int>(table.size()) - 1);
    return &table[static_cast<std::size_t>(index)];
}

/// The base's fire with the file's fire keys on top; none when rate or range is
/// not positive (as DOS).
std::optional<formats::AisFire> merge_fire(
    const JsonItem& file, const std::optional<formats::AisFire>& base) {
    formats::AisFire value = base.value_or(formats::AisFire{});
    value.muzzle_x = field(file, "fireMuzzleX", value.muzzle_x);
    value.muzzle_y = field(file, "fireMuzzleY", value.muzzle_y);
    value.muzzle_z = field(file, "fireMuzzleZ", value.muzzle_z);
    value.ammo = field(file, "fireAmmo", value.ammo);
    value.speed = field(file, "fireSpeed", value.speed);
    value.rate = field(file, "fireRate", value.rate);
    value.range = field(file, "fireRange", value.range);
    value.aim_gate = field(file, "fireAimGate", value.aim_gate);
    if (value.rate > 0 && value.range > 0) {
        return value;
    }
    return std::nullopt;
}

/// One robot file as a row: its base's fields, the file's on top.
formats::EnemyType read_robot(const JsonItem& file, int type,
                              const std::vector<formats::EnemyType>& table) {
    const std::set<std::string>& allowed = [] () -> const std::set<std::string>& {
        static const std::set<std::string> allowed(ModRobots::keys().begin(),
                                                   ModRobots::keys().end());
        return allowed;
    }();
    for (const retroeng::JsonMember& member : file.members()) {
        if (allowed.find(member.first) == allowed.end()) {
            throw member.second->error("\"" + member.first +
                                       "\" is not a robot key");
        }
    }

    // An existing type is its own base; a new one names its base.
    const bool is_new = type >= static_cast<int>(table.size());
    if (is_new && file.opt("base") == nullptr) {
        throw file.error("type " + std::to_string(type) +
                         " is new: give \"base\", the type it starts from");
    }

    const formats::EnemyType* base_row = row_of(file, "base", table);
    const formats::EnemyType& base =
        base_row != nullptr ? *base_row : table.at(static_cast<std::size_t>(type));

    const JsonItem* model_value = file.opt("model");
    const std::string model =
        model_value != nullptr ? model_value->as_string() : base.model_file;
    const formats::EnemyType* death_row = row_of(file, "death", table);
    const formats::EnemyType& death = death_row != nullptr ? *death_row : base;
    const formats::EnemyType* script_row = row_of(file, "script", table);
    const formats::EnemyType& script = script_row != nullptr ? *script_row : base;

    std::vector<std::uint32_t> record =
        base.record.empty() ? std::vector<std::uint32_t>(7, 0) : base.record;
    record.at(death_spec) = death.record.size() > death_spec
                                ? death.record[death_spec]
                                : 0;
    if (const std::optional<int> stand = optional_int(file, "stand")) {
        record.at(stand_height) = static_cast<std::uint32_t>(*stand);
    }

    formats::EnemyType result;
    result.index = type;
    result.record = std::move(record);
    result.name = model_value != nullptr
                      ? lower_ascii(retroeng::path_stem(
                            retroeng::path_file_name(model)))
                      : base.name;
    result.model_file = model;
    const JsonItem* look_value = file.opt("look");
    result.look =
        look_value != nullptr ? look_value->as_string() : base.look;
    result.state = field(file, "state", base.state);
    result.params = base.params;
    result.hit_points = optional_int(file, "hitPoints")
                            ? file.member("hitPoints").as_int(0, 0x7FFF)
                            : base.hit_points;
    result.speed = field_optional(file, "speed", base.speed);
    result.near = field_optional(file, "near", base.near);
    result.turn = field_optional(file, "turn", base.turn);
    result.axis = field_optional(file, "axis", base.axis);
    result.angle_min = field_optional(file, "angleMin", base.angle_min);
    result.angle_max = field_optional(file, "angleMax", base.angle_max);
    result.range = field_optional(file, "range", base.range);
    result.altitude = field_optional(file, "altitude", base.altitude);
    result.vertical_accel =
        field_optional(file, "verticalAccel", base.vertical_accel);
    result.avoid_radius =
        field_optional(file, "avoidRadius", base.avoid_radius);
    result.forward_speed =
        field_optional(file, "forwardSpeed", base.forward_speed);
    result.shape_height =
        field_optional(file, "shapeHeight", base.shape_height);
    result.fire = merge_fire(file, base.fire);
    result.script_va = script.script_va;
    result.events = script.events;
    result.engine_sound = field_optional(file, "engineSound", base.engine_sound);
    result.death = death.death;
    result.death_kind = death.death_kind;
    const formats::EnemyType* segments_row = row_of(file, "segments", table);
    result.segments =
        (segments_row != nullptr ? *segments_row : base).segments;
    return result;
}

/// Grows rows to reach type, with empty placeholders between, and sets it.
void put(std::vector<formats::EnemyType>& rows,
         const formats::EnemyType& row) {
    while (static_cast<int>(rows.size()) <= row.index) {
        formats::EnemyType placeholder;
        placeholder.index = static_cast<int>(rows.size());
        rows.push_back(std::move(placeholder));
    }
    rows[static_cast<std::size_t>(row.index)] = row;
}

}  // namespace

const std::vector<std::string>& ModRobots::keys() {
    static const std::vector<std::string> names = {
        "type",           "base",        "model",
        "look",           "state",       "hitPoints",
        "speed",          "near",        "turn",
        "axis",           "angleMin",    "angleMax",
        "range",          "altitude",    "verticalAccel",
        "avoidRadius",    "forwardSpeed", "stand",
        "fireAmmo",       "fireRate",    "fireRange",
        "fireSpeed",      "fireMuzzleX", "fireMuzzleY",
        "fireMuzzleZ",    "fireAimGate", "script",
        "segments",       "death",       "engineSound",
        "comment",
    };
    return names;
}

std::vector<formats::EnemyType> ModRobots::apply(
    const std::vector<formats::EnemyType>& table,
    retroeng::VirtualFileSystem* mods) {
    std::vector<std::string> files;
    if (mods != nullptr) {
        for (const std::string& path : mods->enumerate(folder)) {
            if (ends_with_json(path)) {
                files.push_back(path);
            }
        }
    }
    if (files.empty()) {
        return table;
    }

    std::vector<formats::EnemyType> rows = table;
    std::map<int, std::string> owner;
    for (const std::string& path : files) {
        const std::shared_ptr<retroeng::VfsMountInfo> mount = mods->resolve(path);
        const std::string label =
            (mount != nullptr ? mount->name : std::string()) + ":" + path;
        try {
            const std::vector<std::uint8_t> bytes = mods->read_all_bytes(path);
            const JsonItem file = JsonItem::parse(text_of(bytes)).as_object();
            const int type = file.member("type").as_int(0, max_type);
            const auto found = owner.find(type);
            if (found != owner.end()) {
                throw file.member("type").error(
                    "type " + std::to_string(type) + " is taken by " +
                    found->second);
            }
            owner.emplace(type, label);
            put(rows, read_robot(file, type, table));
        } catch (const retroeng::JsonDataException& error) {
            throw std::runtime_error("Robot " + label + ": " + error.what());
        }
    }
    return rows;
}

}  // namespace skynet::data
