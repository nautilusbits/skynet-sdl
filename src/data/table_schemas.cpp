#include "data/table_schemas.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <initializer_list>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

#include "retroeng/core/file_io.h"
#include "retroeng/core/json.h"
#include "formats/ais_data.h"

namespace skynet::data {

namespace {

using retroeng::JsonItem;

std::string lower_ascii(std::string text) {
    for (char& c : text) {
        if (c >= 'A' && c <= 'Z') {
            c = static_cast<char>(c - 'A' + 'a');
        }
    }
    return text;
}

std::string upper_ascii(std::string text) {
    for (char& c : text) {
        if (c >= 'a' && c <= 'z') {
            c = static_cast<char>(c - 'a' + 'A');
        }
    }
    return text;
}

int read_int(const JsonItem& object, std::string_view key) {
    return object.member(key).as_int();
}

std::uint32_t read_uint(const JsonItem& object, std::string_view key) {
    return object.member(key).as_uint();
}

std::string read_string(const JsonItem& object, std::string_view key) {
    return object.member(key).as_string();
}

std::vector<int> read_ints(const JsonItem& object, std::string_view key) {
    return object.member(key).to_array(
        [](const JsonItem& item) { return item.as_int(); });
}

/// A finite number, as F() in the C# schema.
double read_finite(const JsonItem& object, std::string_view key) {
    const JsonItem& value = object.member(key);
    const double number = value.as_double();
    if (!std::isfinite(number)) {
        throw value.error("expected a number");
    }
    return number;
}

/// A finite number 0 or more, as D() in the C# schema.
double read_non_negative(const JsonItem& object, std::string_view key) {
    const JsonItem& value = object.member(key);
    const double number = value.as_double();
    if (!std::isfinite(number) || number < 0) {
        throw value.error("expected a number 0 or more");
    }
    return number;
}

/// A number in `min`..`max` (inclusive).
double read_between(const JsonItem& object, std::string_view key, double min,
                    double max) {
    const JsonItem& value = object.member(key);
    const double number = value.as_double();
    if (!(number >= min && number <= max)) {
        throw value.error("expected a number " + table_schemas::format_number(min) +
                          " to " + table_schemas::format_number(max));
    }
    return number;
}

std::optional<int> read_optional_int(const JsonItem& object,
                                     std::string_view key) {
    const JsonItem* value = object.opt(key);
    return value != nullptr ? std::optional<int>(value->as_int()) : std::nullopt;
}

JsonItem optional_int_item(const std::optional<int>& value) {
    return value ? JsonItem(*value) : JsonItem::null();
}

template <typename T, typename Make>
JsonItem array_of(const std::vector<T>& values, Make make) {
    std::vector<JsonItem> items;
    items.reserve(values.size());
    for (const T& value : values) {
        items.push_back(make(value));
    }
    return JsonItem::new_array(std::move(items));
}

JsonItem ints_item(const std::vector<int>& values) {
    return array_of(values, [](int value) { return JsonItem(value); });
}

template <typename E>
E enum_from(const JsonItem& value,
            const std::vector<std::pair<const char*, E>>& names) {
    const std::string text = value.as_string();
    std::string options;
    for (const auto& entry : names) {
        if (text == entry.first) {
            return entry.second;
        }
        if (!options.empty()) {
            options += ", ";
        }
        options += entry.first;
    }
    throw value.error("expected one of " + options);
}

template <typename E>
std::string enum_name(
    E value, const std::vector<std::pair<const char*, E>>& names) {
    for (const auto& entry : names) {
        if (entry.second == value) {
            return entry.first;
        }
    }
    return "Unknown";
}

const std::vector<std::pair<const char*, formats::AisOpKind>>&
op_kind_names() {
    static const std::vector<std::pair<const char*, formats::AisOpKind>>
        names = {{"End", formats::AisOpKind::End},
                 {"If", formats::AisOpKind::If},
                 {"Goto", formats::AisOpKind::Goto},
                 {"Wait", formats::AisOpKind::Wait},
                 {"Anim", formats::AisOpKind::Anim},
                 {"Sound", formats::AisOpKind::Sound},
                 {"Set", formats::AisOpKind::Set},
                 {"SetFn", formats::AisOpKind::SetFn},
                 {"Add", formats::AisOpKind::Add}};
    return names;
}

const std::vector<std::pair<const char*, formats::AisPredicate>>&
predicate_names() {
    static const std::vector<
        std::pair<const char*, formats::AisPredicate>>
        names = {{"Unknown", formats::AisPredicate::Unknown},
                 {"See", formats::AisPredicate::See},
                 {"Distance", formats::AisPredicate::Distance},
                 {"Bearing", formats::AisPredicate::Bearing},
                 {"BearingAbs", formats::AisPredicate::BearingAbs},
                 {"Random", formats::AisPredicate::Random},
                 {"AngleToPlayer", formats::AisPredicate::AngleToPlayer},
                 {"AnimFlags", formats::AisPredicate::AnimFlags},
                 {"Flags", formats::AisPredicate::Flags}};
    return names;
}

const std::vector<std::pair<const char*, formats::AisCompare>>&
compare_names() {
    static const std::vector<std::pair<const char*, formats::AisCompare>>
        names = {{"None", formats::AisCompare::None},
                 {"Le", formats::AisCompare::Le},
                 {"Lt", formats::AisCompare::Lt},
                 {"Gt", formats::AisCompare::Gt},
                 {"Eq0", formats::AisCompare::Eq0},
                 {"Ne0", formats::AisCompare::Ne0}};
    return names;
}

/// A table whose rows are an array of TRow, each named by `key`: a mod's rows
/// replace those of their keys, and its new keys are appended in its order.
template <typename TRow, typename KeyFn>
TableSchema<std::vector<TRow>> rows_schema(
    std::function<TRow(const JsonItem&)> read,
    std::function<JsonItem(const TRow&)> write, KeyFn key) {
    using TKey = std::invoke_result_t<KeyFn, const TRow&>;
    // The rows of under, each replaced by over's row of its key; over's new
    // keys appended in its order.
    auto merge = [key](const std::vector<TRow>& under,
                       const std::vector<TRow>& over) {
        std::vector<TRow> rows = under;
        std::map<TKey, std::size_t> at;
        for (std::size_t i = 0; i < rows.size(); ++i) {
            at.emplace(key(rows[i]), i);
        }
        for (const TRow& row : over) {
            const TKey row_key = key(row);
            const auto found = at.find(row_key);
            if (found != at.end()) {
                rows[found->second] = row;
                continue;
            }
            at.emplace(row_key, rows.size());
            rows.push_back(row);
        }
        return rows;
    };

    std::function<std::vector<TRow>(const JsonItem&)> read_rows =
        [read](const JsonItem& rows) { return rows.to_array(read); };
    std::function<JsonItem(const std::vector<TRow>&)> write_rows =
        [write](const std::vector<TRow>& rows) {
            return array_of(rows, write);
        };

    return TableSchema<std::vector<TRow>>(std::move(read_rows),
                                          std::move(write_rows), merge);
}

std::string read_level(const JsonItem& row) {
    const JsonItem& value = row.member("level");
    const std::string text = value.as_string();
    for (const std::string& level : table_schemas::levels()) {
        if (text == level) {
            return text;
        }
    }
    std::string options;
    for (const std::string& level : table_schemas::levels()) {
        if (!options.empty()) {
            options += ", ";
        }
        options += level;
    }
    throw value.error("expected one of " + options);
}

JsonItem fire_item(const formats::AisFire& fire) {
    JsonItem result = JsonItem::new_object();
    result.add("muzzleX", fire.muzzle_x);
    result.add("muzzleY", fire.muzzle_y);
    result.add("muzzleZ", fire.muzzle_z);
    result.add("ammo", fire.ammo);
    result.add("speed", fire.speed);
    result.add("rate", fire.rate);
    result.add("range", fire.range);
    result.add("aimGate", fire.aim_gate);
    return result;
}

formats::EnemyType read_enemy(const JsonItem& row) {
    formats::EnemyType enemy;
    enemy.index = read_int(row, "index");
    enemy.record = row.member("record").to_array(
        [](const JsonItem& item) {
            return static_cast<std::uint32_t>(item.as_uint());
        });
    enemy.name = read_string(row, "name");
    enemy.model_file = read_string(row, "modelFile");
    enemy.state = read_int(row, "state");
    enemy.params = read_ints(row, "params");
    enemy.hit_points = read_int(row, "hitPoints");
    enemy.speed = read_optional_int(row, "speed");
    enemy.near = read_optional_int(row, "near");
    enemy.turn = read_optional_int(row, "turn");
    enemy.axis = read_optional_int(row, "axis");
    enemy.angle_min = read_optional_int(row, "angleMin");
    enemy.angle_max = read_optional_int(row, "angleMax");
    enemy.range = read_optional_int(row, "range");
    enemy.altitude = read_optional_int(row, "altitude");
    enemy.vertical_accel = read_optional_int(row, "verticalAccel");
    enemy.avoid_radius = read_optional_int(row, "avoidRadius");
    enemy.forward_speed = read_optional_int(row, "forwardSpeed");
    enemy.shape_height = read_optional_int(row, "shapeHeight");

    const JsonItem& fire = row.member("fire");
    if (!fire.is_null()) {
        formats::AisFire values;
        values.muzzle_x = read_int(fire, "muzzleX");
        values.muzzle_y = read_int(fire, "muzzleY");
        values.muzzle_z = read_int(fire, "muzzleZ");
        values.ammo = read_int(fire, "ammo");
        values.speed = read_int(fire, "speed");
        values.rate = read_int(fire, "rate");
        values.range = read_int(fire, "range");
        values.aim_gate = read_int(fire, "aimGate");
        enemy.fire = values;
    }

    const JsonItem& script_va = row.member("scriptVa");
    if (!script_va.is_null()) {
        enemy.script_va = script_va.as_uint();
    }

    enemy.events = row.member("events").to_array(
        [](const JsonItem& item) {
            formats::AisFrameEvent event;
            event.frame = read_int(item, "frame");
            event.sound = read_int(item, "sound");
            return event;
        });
    enemy.engine_sound = read_optional_int(row, "engineSound");

    enemy.death = row.member("death").to_array(
        [](const JsonItem& item) {
            formats::EnemyDeathPart part;
            part.type = read_int(item, "type");
            part.x = read_int(item, "x");
            part.y = read_int(item, "y");
            part.z = read_int(item, "z");
            return part;
        });
    enemy.death_kind = read_optional_int(row, "deathKind");

    enemy.segments = row.member("segments").to_array(
        [](const JsonItem& item) {
            formats::EnemySegment segment;
            segment.child_type = read_int(item, "childType");
            segment.x = read_int(item, "x");
            segment.y = read_int(item, "y");
            segment.z = read_int(item, "z");
            segment.pitch = read_int(item, "pitch");
            segment.yaw = read_int(item, "yaw");
            segment.roll = read_int(item, "roll");
            return segment;
        });
    return enemy;
}

JsonItem write_enemy(const formats::EnemyType& enemy) {
    JsonItem result = JsonItem::new_object();
    result.add("index", enemy.index);
    result.add("record", array_of(enemy.record,
                                  [](std::uint32_t value) {
                                      return JsonItem(value);
                                  }));
    result.add("name", enemy.name);
    result.add("modelFile", enemy.model_file);
    result.add("state", enemy.state);
    result.add("params", ints_item(enemy.params));
    result.add("hitPoints", enemy.hit_points);
    result.add("speed", optional_int_item(enemy.speed));
    result.add("near", optional_int_item(enemy.near));
    result.add("turn", optional_int_item(enemy.turn));
    result.add("axis", optional_int_item(enemy.axis));
    result.add("angleMin", optional_int_item(enemy.angle_min));
    result.add("angleMax", optional_int_item(enemy.angle_max));
    result.add("range", optional_int_item(enemy.range));
    result.add("altitude", optional_int_item(enemy.altitude));
    result.add("verticalAccel", optional_int_item(enemy.vertical_accel));
    result.add("avoidRadius", optional_int_item(enemy.avoid_radius));
    result.add("forwardSpeed", optional_int_item(enemy.forward_speed));
    result.add("shapeHeight", optional_int_item(enemy.shape_height));
    result.add("fire", enemy.fire ? fire_item(*enemy.fire) : JsonItem::null());
    result.add("scriptVa",
               enemy.script_va ? JsonItem(*enemy.script_va) : JsonItem::null());
    result.add("events",
               array_of(enemy.events, [](const formats::AisFrameEvent& event) {
                   JsonItem item = JsonItem::new_object();
                   item.add("frame", event.frame);
                   item.add("sound", event.sound);
                   return item;
               }));
    result.add("engineSound", optional_int_item(enemy.engine_sound));
    result.add("death",
               array_of(enemy.death, [](const formats::EnemyDeathPart& part) {
                   JsonItem item = JsonItem::new_object();
                   item.add("type", part.type);
                   item.add("x", part.x);
                   item.add("y", part.y);
                   item.add("z", part.z);
                   return item;
               }));
    result.add("deathKind", optional_int_item(enemy.death_kind));
    result.add("segments",
               array_of(enemy.segments, [](const formats::EnemySegment& segment) {
                   JsonItem item = JsonItem::new_object();
                   item.add("childType", segment.child_type);
                   item.add("x", segment.x);
                   item.add("y", segment.y);
                   item.add("z", segment.z);
                   item.add("pitch", segment.pitch);
                   item.add("yaw", segment.yaw);
                   item.add("roll", segment.roll);
                   return item;
               }));
    return result;
}

}  // namespace

SoundEventRow SoundEventRow::make_default(std::string sample) {
    SoundEventRow row;
    row.sample = std::move(sample);
    return row;
}

std::string SoundEventRow::key_of(std::string_view sample) {
    return upper_ascii(retroeng::path_stem(
        retroeng::path_file_name(std::string(sample))));
}

namespace table_schemas {

std::string format_number(double value) {
    char buffer[64];
    const auto result = std::to_chars(buffer, buffer + sizeof(buffer), value);
    std::string text(buffer, result.ptr);
    // C# "R" writes the exponent uppercase with a sign and two digits; some
    // standard libraries stop at the shortest form ("1e+5").
    const std::size_t exponent = text.find('e');
    if (exponent != std::string::npos) {
        text[exponent] = 'E';
        std::size_t sign = exponent + 1;
        if (sign < text.size() && text[sign] != '+' && text[sign] != '-') {
            text.insert(sign, 1, '+');
        }
        if (text.size() - sign - 1 < 2) {
            text.insert(sign + 1, 2 - (text.size() - sign - 1), '0');
        }
    }
    return text;
}

retroeng::JsonItem number(double value) {
    return retroeng::JsonItem::parse(format_number(value));
}

const std::vector<std::string>& levels() {
    static const std::vector<std::string> names = {"low", "medium", "high"};
    return names;
}

const TableSchema<std::vector<AmmoRow>>& ammo() {
    static const TableSchema<std::vector<AmmoRow>> schema = rows_schema<AmmoRow>(
        [](const JsonItem& row) {
            AmmoRow value;
            value.index = read_int(row, "index");
            value.callback = read_uint(row, "callback");
            value.family = read_string(row, "family");
            value.model = read_string(row, "model");
            value.look = read_int(row, "look");
            value.effect = read_int(row, "effect");
            value.damage = read_int(row, "damage");
            value.size = read_int(row, "size");
            value.life = read_int(row, "life");
            value.fire_sound = read_int(row, "fireSound");
            value.impact_sound = read_int(row, "impactSound");
            value.reach = read_int(row, "reach");
            value.flags = read_int(row, "flags");
            value.pieces = read_int(row, "pieces");
            value.piece_type = read_int(row, "pieceType");
            return value;
        },
        [](const AmmoRow& value) {
            JsonItem row = JsonItem::new_object();
            row.add("index", value.index);
            row.add("callback", value.callback);
            row.add("family", value.family);
            row.add("model", value.model);
            row.add("look", value.look);
            row.add("effect", value.effect);
            row.add("damage", value.damage);
            row.add("size", value.size);
            row.add("life", value.life);
            row.add("fireSound", value.fire_sound);
            row.add("impactSound", value.impact_sound);
            row.add("reach", value.reach);
            row.add("flags", value.flags);
            row.add("pieces", value.pieces);
            row.add("pieceType", value.piece_type);
            return row;
        },
        [](const AmmoRow& value) { return value.index; });
    return schema;
}

const TableSchema<std::vector<WeaponRow>>& weapons() {
    static const TableSchema<std::vector<WeaponRow>> schema =
        rows_schema<WeaponRow>(
            [](const JsonItem& row) {
                WeaponRow value;
                value.index = read_int(row, "index");
                value.view_x = read_int(row, "viewX");
                value.ammo = read_int(row, "ammo");
                value.speed = read_int(row, "speed");
                value.lift = read_int(row, "lift");
                value.rate = read_int(row, "rate");
                value.muzzle_x = read_int(row, "muzzleX");
                value.muzzle_y = read_int(row, "muzzleY");
                value.muzzle_z = read_int(row, "muzzleZ");
                value.fire_sound = read_int(row, "fireSound");
                value.pool = read_int(row, "pool");
                value.cost = read_int(row, "cost");
                value.select_sound = read_int(row, "selectSound");
                value.dry_sound = read_int(row, "drySound");
                value.flags = read_int(row, "flags");
                value.recoil = read_optional_int(row, "recoil").value_or(0);
                return value;
            },
            [](const WeaponRow& value) {
                JsonItem row = JsonItem::new_object();
                row.add("index", value.index);
                row.add("viewX", value.view_x);
                row.add("ammo", value.ammo);
                row.add("speed", value.speed);
                row.add("lift", value.lift);
                row.add("rate", value.rate);
                row.add("muzzleX", value.muzzle_x);
                row.add("muzzleY", value.muzzle_y);
                row.add("muzzleZ", value.muzzle_z);
                row.add("fireSound", value.fire_sound);
                row.add("pool", value.pool);
                row.add("cost", value.cost);
                row.add("selectSound", value.select_sound);
                row.add("drySound", value.dry_sound);
                row.add("flags", value.flags);
                row.add("recoil", value.recoil);
                return row;
            },
            [](const WeaponRow& value) { return value.index; });
    return schema;
}

const TableSchema<std::vector<PoolRow>>& pools() {
    static const TableSchema<std::vector<PoolRow>> schema = rows_schema<PoolRow>(
        [](const JsonItem& row) {
            PoolRow value;
            value.index = read_int(row, "index");
            value.current = read_int(row, "current");
            value.initial = read_int(row, "initial");
            value.max = read_int(row, "max");
            return value;
        },
        [](const PoolRow& value) {
            JsonItem row = JsonItem::new_object();
            row.add("index", value.index);
            row.add("current", value.current);
            row.add("initial", value.initial);
            row.add("max", value.max);
            return row;
        },
        [](const PoolRow& value) { return value.index; });
    return schema;
}

const TableSchema<StartLists>& start_lists() {
    static const TableSchema<StartLists> schema(
        [](const JsonItem& row) {
            StartLists value;
            value.sky_net = read_ints(row, "skyNet");
            value.future_shock = read_ints(row, "futureShock");
            return value;
        },
        [](const StartLists& value) {
            JsonItem row = JsonItem::new_object();
            row.add("skyNet", ints_item(value.sky_net));
            row.add("futureShock", ints_item(value.future_shock));
            return row;
        });
    return schema;
}

const TableSchema<std::vector<PieceRow>>& pieces() {
    static const TableSchema<std::vector<PieceRow>> schema =
        rows_schema<PieceRow>(
            [](const JsonItem& row) {
                PieceRow value;
                value.type = read_int(row, "type");
                value.sprite = read_int(row, "sprite");
                value.life = read_int(row, "life");
                value.speed = read_int(row, "speed");
                value.spread = read_int(row, "spread");
                value.flags = read_int(row, "flags");
                return value;
            },
            [](const PieceRow& value) {
                JsonItem row = JsonItem::new_object();
                row.add("type", value.type);
                row.add("sprite", value.sprite);
                row.add("life", value.life);
                row.add("speed", value.speed);
                row.add("spread", value.spread);
                row.add("flags", value.flags);
                return row;
            },
            [](const PieceRow& value) { return value.type; });
    return schema;
}

const TableSchema<std::vector<DestructionRow>>& destruction() {
    static const TableSchema<std::vector<DestructionRow>> schema =
        rows_schema<DestructionRow>(
            [](const JsonItem& row) {
                DestructionRow value;
                value.index = read_int(row, "index");
                value.effects = read_ints(row, "effects");
                value.spread = read_int(row, "spread");
                value.drop_list = read_int(row, "dropList");
                value.sound = read_int(row, "sound");
                return value;
            },
            [](const DestructionRow& value) {
                JsonItem row = JsonItem::new_object();
                row.add("index", value.index);
                row.add("effects", ints_item(value.effects));
                row.add("spread", value.spread);
                row.add("dropList", value.drop_list);
                row.add("sound", value.sound);
                return row;
            },
            [](const DestructionRow& value) { return value.index; });
    return schema;
}

const TableSchema<std::vector<DropListRow>>& drop_lists() {
    static const TableSchema<std::vector<DropListRow>> schema =
        rows_schema<DropListRow>(
            [](const JsonItem& row) {
                DropListRow value;
                value.index = read_int(row, "index");
                value.sprites = read_ints(row, "sprites");
                return value;
            },
            [](const DropListRow& value) {
                JsonItem row = JsonItem::new_object();
                row.add("index", value.index);
                row.add("sprites", ints_item(value.sprites));
                return row;
            },
            [](const DropListRow& value) { return value.index; });
    return schema;
}

const TableSchema<LocationTable>& locations() {
    static const TableSchema<LocationTable> schema(
        [](const JsonItem& row) {
            LocationTable value;
            value.prefix = read_string(row, "prefix");
            value.rows =
                row.member("rows").to_array([](const JsonItem& item) {
                    LocationRow entry;
                    entry.map = read_int(item, "map");
                    entry.name = read_string(item, "name");
                    return entry;
                });
            return value;
        },
        [](const LocationTable& value) {
            JsonItem row = JsonItem::new_object();
            row.add("prefix", value.prefix);
            row.add("rows", array_of(value.rows, [](const LocationRow& entry) {
                        JsonItem item = JsonItem::new_object();
                        item.add("map", entry.map);
                        item.add("name", entry.name);
                        return item;
                    }));
            return row;
        });
    return schema;
}

const TableSchema<MissionEnemies>& mission_enemies() {
    static const TableSchema<MissionEnemies> schema(
        [](const JsonItem& row) {
            MissionEnemies value;
            value.sky_net = read_ints(row, "skyNet");
            value.future_shock = read_ints(row, "futureShock");
            return value;
        },
        [](const MissionEnemies& value) {
            JsonItem row = JsonItem::new_object();
            row.add("skyNet", ints_item(value.sky_net));
            row.add("futureShock", ints_item(value.future_shock));
            return row;
        });
    return schema;
}

const TableSchema<std::vector<formats::AisOp>>& ais_ops() {
    static const TableSchema<std::vector<formats::AisOp>> schema =
        rows_schema<formats::AisOp>(
            [](const JsonItem& row) {
                formats::AisOp value;
                value.va = read_uint(row, "va");
                value.kind = enum_from(row.member("kind"), op_kind_names());
                value.handler = read_uint(row, "handler");
                value.a = read_int(row, "a");
                value.b = read_int(row, "b");
                value.c = read_int(row, "c");
                value.predicate =
                    enum_from(row.member("predicate"), predicate_names());
                value.predicate_handler = read_uint(row, "predicateHandler");
                value.compare = enum_from(row.member("compare"), compare_names());
                value.target = read_uint(row, "target");
                value.anim_va = read_uint(row, "animVa");
                return value;
            },
            [](const formats::AisOp& value) {
                JsonItem row = JsonItem::new_object();
                row.add("va", value.va);
                row.add("kind", enum_name(value.kind, op_kind_names()));
                row.add("handler", value.handler);
                row.add("a", value.a);
                row.add("b", value.b);
                row.add("c", value.c);
                row.add("predicate", enum_name(value.predicate, predicate_names()));
                row.add("predicateHandler", value.predicate_handler);
                row.add("compare", enum_name(value.compare, compare_names()));
                row.add("target", value.target);
                row.add("animVa", value.anim_va);
                return row;
            },
            [](const formats::AisOp& value) { return value.va; });
    return schema;
}

const TableSchema<std::vector<formats::AisAnimBlock>>& ais_anims() {
    static const TableSchema<std::vector<formats::AisAnimBlock>> schema =
        rows_schema<formats::AisAnimBlock>(
            [](const JsonItem& row) {
                formats::AisAnimBlock value;
                value.va = read_uint(row, "va");
                value.type = read_uint(row, "type");
                value.count = read_uint(row, "count");
                value.raw_fps = read_uint(row, "rawFps");
                value.flags = static_cast<std::uint16_t>(
                    row.member("flags").as_int(0, 0xFFFF));
                value.frames = row.member("frames").to_array(
                    [](const JsonItem& item) {
                        formats::AisAnimFrame frame;
                        frame.frame = static_cast<std::uint16_t>(
                            item.member("frame").as_int(0, 0xFFFF));
                        frame.flags = static_cast<std::uint16_t>(
                            item.member("flags").as_int(0, 0xFFFF));
                        return frame;
                    });
                return value;
            },
            [](const formats::AisAnimBlock& value) {
                JsonItem row = JsonItem::new_object();
                row.add("va", value.va);
                row.add("type", value.type);
                row.add("count", value.count);
                row.add("rawFps", value.raw_fps);
                row.add("flags", static_cast<int>(value.flags));
                row.add("frames",
                        array_of(value.frames, [](const formats::AisAnimFrame& frame) {
                            JsonItem item = JsonItem::new_object();
                            item.add("frame", static_cast<int>(frame.frame));
                            item.add("flags", static_cast<int>(frame.flags));
                            return item;
                        }));
                return row;
            },
            [](const formats::AisAnimBlock& value) { return value.va; });
    return schema;
}

const TableSchema<std::vector<ItemRow>>& items() {
    static const TableSchema<std::vector<ItemRow>> schema = rows_schema<ItemRow>(
        [](const JsonItem& row) {
            ItemRow value;
            value.sprite = read_int(row, "sprite");
            value.pool = read_int(row, "pool");
            value.amount = read_int(row, "amount");
            value.heal = row.member("heal").as_int(0, 100);
            value.armour = read_int(row, "armour");
            value.weapon = read_int(row, "weapon");
            value.message = read_string(row, "message");
            return value;
        },
        [](const ItemRow& value) {
            JsonItem row = JsonItem::new_object();
            row.add("sprite", value.sprite);
            row.add("pool", value.pool);
            row.add("amount", value.amount);
            row.add("heal", value.heal);
            row.add("armour", value.armour);
            row.add("weapon", value.weapon);
            row.add("message", value.message);
            return row;
        },
        [](const ItemRow& value) { return value.sprite; });
    return schema;
}

const TableSchema<std::vector<DifficultyRow>>& difficulty() {
    static const TableSchema<std::vector<DifficultyRow>> schema =
        rows_schema<DifficultyRow>(
            [](const JsonItem& row) {
                DifficultyRow value;
                value.level = read_level(row);
                value.enemy_fire = read_finite(row, "enemyFire");
                value.damage_to_enemy = read_finite(row, "damageToEnemy");
                value.damage_to_player = read_finite(row, "damageToPlayer");
                value.armour_regen = read_finite(row, "armourRegen");
                return value;
            },
            [](const DifficultyRow& value) {
                JsonItem row = JsonItem::new_object();
                row.add("level", value.level);
                row.add("enemyFire", number(value.enemy_fire));
                row.add("damageToEnemy", number(value.damage_to_enemy));
                row.add("damageToPlayer", number(value.damage_to_player));
                row.add("armourRegen", number(value.armour_regen));
                return row;
            },
            [](const DifficultyRow& value) { return value.level; });
    return schema;
}

const TableSchema<std::vector<SpriteModelRow>>& sprite_models() {
    static const TableSchema<std::vector<SpriteModelRow>> schema =
        rows_schema<SpriteModelRow>(
            [](const JsonItem& row) {
                SpriteModelRow value;
                value.sprite = read_string(row, "sprite");
                value.model = read_string(row, "model");
                value.scale = read_non_negative(row, "scale");
                value.yaw = read_finite(row, "yaw");
                value.spin = read_finite(row, "spin");
                value.bob = read_non_negative(row, "bob");
                value.offset_y = read_finite(row, "offsetY");
                return value;
            },
            [](const SpriteModelRow& value) {
                JsonItem row = JsonItem::new_object();
                row.add("sprite", value.sprite);
                row.add("model", value.model);
                row.add("scale", number(value.scale));
                row.add("yaw", number(value.yaw));
                row.add("spin", number(value.spin));
                row.add("bob", number(value.bob));
                row.add("offsetY", number(value.offset_y));
                return row;
            },
            [](const SpriteModelRow& value) { return value.sprite; });
    return schema;
}

const TableSchema<std::vector<SoundEventRow>>& sounds() {
    static const TableSchema<std::vector<SoundEventRow>> schema =
        rows_schema<SoundEventRow>(
            [](const JsonItem& row) {
                SoundEventRow value;
                value.sample = read_string(row, "sample");
                value.volume =
                    read_between(row, "volume", 0, SoundEventRow::max_volume);
                value.range = read_non_negative(row, "range");
                value.pitch = read_between(row, "pitch", SoundEventRow::min_pitch,
                                           SoundEventRow::max_pitch);
                value.priority = read_int(row, "priority");
                value.loop = row.member("loop").as_bool();
                return value;
            },
            [](const SoundEventRow& value) {
                JsonItem row = JsonItem::new_object();
                row.add("sample", value.sample);
                row.add("volume", number(value.volume));
                row.add("range", number(value.range));
                row.add("pitch", number(value.pitch));
                row.add("priority", value.priority);
                row.add("loop", value.loop);
                return row;
            },
            [](const SoundEventRow& value) {
                return SoundEventRow::key_of(value.sample);
            });
    return schema;
}

const TableSchema<std::vector<EffectRow>>& effects() {
    static const TableSchema<std::vector<EffectRow>> schema =
        rows_schema<EffectRow>(
            [](const JsonItem& row) {
                EffectRow value;
                value.effect = read_string(row, "effect");
                value.low = row.member("low").as_int(0, EffectRow::max_count);
                value.high = row.member("high").as_int(0, EffectRow::max_count);
                value.life = read_finite(row, "life");
                value.size = read_finite(row, "size");
                value.speed = read_finite(row, "speed");
                value.rise = read_finite(row, "rise");
                value.spread = read_finite(row, "spread");
                value.gravity = read_finite(row, "gravity");
                value.intensity = read_finite(row, "intensity");
                value.flicker = read_finite(row, "flicker");
                value.r = read_between(row, "r", 0, 1);
                value.g = read_between(row, "g", 0, 1);
                value.b = read_between(row, "b", 0, 1);
                return value;
            },
            [](const EffectRow& value) {
                JsonItem row = JsonItem::new_object();
                row.add("effect", value.effect);
                row.add("low", value.low);
                row.add("high", value.high);
                row.add("life", number(value.life));
                row.add("size", number(value.size));
                row.add("speed", number(value.speed));
                row.add("rise", number(value.rise));
                row.add("spread", number(value.spread));
                row.add("gravity", number(value.gravity));
                row.add("intensity", number(value.intensity));
                row.add("flicker", number(value.flicker));
                row.add("r", number(value.r));
                row.add("g", number(value.g));
                row.add("b", number(value.b));
                return row;
            },
            [](const EffectRow& value) { return lower_ascii(value.effect); });
    return schema;
}

const TableSchema<std::vector<SkyRow>>& skies() {
    static const TableSchema<std::vector<SkyRow>> schema = rows_schema<SkyRow>(
        [](const JsonItem& row) {
            SkyRow value;
            value.map = read_int(row, "map");
            value.horizon_r = read_between(row, "horizonR", 0, 1);
            value.horizon_g = read_between(row, "horizonG", 0, 1);
            value.horizon_b = read_between(row, "horizonB", 0, 1);
            value.low_r = read_between(row, "lowR", 0, 1);
            value.low_g = read_between(row, "lowG", 0, 1);
            value.low_b = read_between(row, "lowB", 0, 1);
            value.zenith_r = read_between(row, "zenithR", 0, 1);
            value.zenith_g = read_between(row, "zenithG", 0, 1);
            value.zenith_b = read_between(row, "zenithB", 0, 1);
            value.glow_r = read_between(row, "glowR", 0, 1);
            value.glow_g = read_between(row, "glowG", 0, 1);
            value.glow_b = read_between(row, "glowB", 0, 1);
            value.sun_elevation = read_between(row, "sunElevation", -5, 45);
            value.glow_width = read_between(row, "glowWidth", 1, 180);
            value.cover = read_between(row, "cover", 0, 1);
            value.cloud_r = read_between(row, "cloudR", 0, 1);
            value.cloud_g = read_between(row, "cloudG", 0, 1);
            value.cloud_b = read_between(row, "cloudB", 0, 1);
            return value;
        },
        [](const SkyRow& value) {
            JsonItem row = JsonItem::new_object();
            row.add("map", value.map);
            row.add("horizonR", number(value.horizon_r));
            row.add("horizonG", number(value.horizon_g));
            row.add("horizonB", number(value.horizon_b));
            row.add("lowR", number(value.low_r));
            row.add("lowG", number(value.low_g));
            row.add("lowB", number(value.low_b));
            row.add("zenithR", number(value.zenith_r));
            row.add("zenithG", number(value.zenith_g));
            row.add("zenithB", number(value.zenith_b));
            row.add("glowR", number(value.glow_r));
            row.add("glowG", number(value.glow_g));
            row.add("glowB", number(value.glow_b));
            row.add("sunElevation", number(value.sun_elevation));
            row.add("glowWidth", number(value.glow_width));
            row.add("cover", number(value.cover));
            row.add("cloudR", number(value.cloud_r));
            row.add("cloudG", number(value.cloud_g));
            row.add("cloudB", number(value.cloud_b));
            return row;
        },
        [](const SkyRow& value) { return value.map; });
    return schema;
}

const TableSchema<std::vector<NightSkyRow>>& night_skies() {
    static const TableSchema<std::vector<NightSkyRow>> schema =
        rows_schema<NightSkyRow>(
            [](const JsonItem& row) {
                NightSkyRow value;
                value.map = read_int(row, "map");
                value.stars = read_between(row, "stars", 0, 4);
                value.star_brightness =
                    read_between(row, "starBrightness", 0, 4);
                value.milky_way = read_between(row, "milkyWay", 0, 4);
                value.cover = read_between(row, "cover", 0, 1);
                value.cloud_r = read_between(row, "cloudR", 0, 1);
                value.cloud_g = read_between(row, "cloudG", 0, 1);
                value.cloud_b = read_between(row, "cloudB", 0, 1);
                value.moon_glow = read_between(row, "moonGlow", 0, 4);
                return value;
            },
            [](const NightSkyRow& value) {
                JsonItem row = JsonItem::new_object();
                row.add("map", value.map);
                row.add("stars", number(value.stars));
                row.add("starBrightness", number(value.star_brightness));
                row.add("milkyWay", number(value.milky_way));
                row.add("cover", number(value.cover));
                row.add("cloudR", number(value.cloud_r));
                row.add("cloudG", number(value.cloud_g));
                row.add("cloudB", number(value.cloud_b));
                row.add("moonGlow", number(value.moon_glow));
                return row;
            },
            [](const NightSkyRow& value) { return value.map; });
    return schema;
}

const TableSchema<std::vector<formats::EnemyType>>& enemy_types() {
    static const TableSchema<std::vector<formats::EnemyType>> schema =
        rows_schema<formats::EnemyType>(read_enemy, write_enemy,
                                        [](const formats::EnemyType& value) {
                                            return value.index;
                                        });
    return schema;
}

}  // namespace table_schemas

}  // namespace skynet::data
