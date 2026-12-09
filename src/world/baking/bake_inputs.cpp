// Port of MapBaker.cs's BakeTables and BakeInputs.

#include "world/baking/bake_inputs.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <set>
#include <stdexcept>
#include <string>
#include <utility>

#include "retroeng/core/log.h"
#include "data/game_tables.h"
#include "data/table_rows.h"
#include "data/table_schemas.h"
#include "formats/bsa.h"
#include "formats/game_data.h"
#include "formats/md5.h"
#include "world/baking/map_ground.h"
#include "world/lights/lamp_spots.h"
#include "assets/mods/map_layer.h"
#include "assets/mods/map_terrains.h"
#include "assets/mods/mod_content.h"
#include "assets/mods/mod_maps.h"

namespace skynet::baking {
namespace {

bool starts_with(const std::string& text, const char* prefix) {
    const std::size_t length = std::strlen(prefix);
    return text.size() >= length && text.compare(0, length, prefix) == 0;
}

std::string lower(std::string text) {
    for (char& c : text) {
        if (c >= 'A' && c <= 'Z') {
            c = static_cast<char>(c - 'A' + 'a');
        }
    }
    return text;
}

/// 0..n-1 as a string, appended to `out`.
void append_number(std::string& out, int value) {
    out += std::to_string(value);
}

}  // namespace

template <typename T>
std::shared_ptr<const T> BakeMemo::once(Slots<T>& slots, const std::string& key,
                                        const std::function<T()>& make) {
    std::promise<std::shared_ptr<const T>> made;
    std::shared_future<std::shared_ptr<const T>> waiting;
    {
        const std::lock_guard<std::mutex> lock(mutex_);
        const auto found = slots.find(key);
        if (found != slots.end()) {
            waiting = found->second;
        } else {
            slots.emplace(key, made.get_future().share());
        }
    }
    if (waiting.valid()) {
        return waiting.get();
    }

    // Made outside the lock; a failure reaches every waiter.
    try {
        auto value = std::make_shared<const T>(make());
        made.set_value(value);
        return value;
    } catch (...) {
        made.set_exception(std::current_exception());
        throw;
    }
}

std::shared_ptr<const BakeMemo::Input> BakeMemo::input(
    const std::string& name, const std::function<Input()>& read) {
    return once(inputs_, name, read);
}

std::shared_ptr<const std::vector<formats::EnemyType>> BakeMemo::enemy_types(
    const std::function<std::vector<formats::EnemyType>()>& load) {
    return once(enemy_types_, std::string(), load);
}

std::shared_ptr<const MapGround> BakeMemo::ground(
    const std::string& key, const std::function<MapGround()>& build) {
    return once(grounds_, key, build);
}

BakeTables BakeTables::current() {
    BakeTables tables;
    tables.mods = skynet::data::GameTables::mods();
    tables.layers = mods::ModContent::files();
    return tables;
}

const std::string BakeInputs::enemy_types_input() {
    return std::string(table_prefix) + skynet::data::table_names::enemy_types;
}

// G6: LIGHTS:MAP.NNN.
std::string BakeInputs::lights_of(int map) {
    char digits[16];
    std::snprintf(digits, sizeof(digits), "%03d", map);
    return std::string(lights_prefix) + digits;
}

BakeInputs::BakeInputs(const formats::GameData& data, const BakeTables& tables)
    : data_(data), tables_(tables) {}

std::vector<formats::EnemyType> BakeInputs::enemy_types() {
    read(enemy_types_input());
    return load_enemy_types();
}

const std::vector<formats::EnemyType>& BakeInputs::load_enemy_types() {
    if (enemy_types_) {
        return *enemy_types_;
    }

    const auto load = [this] {
        return skynet::data::GameTables::enemy_types(tables_.mods.get());
    };
    enemy_types_ = tables_.memo ? *tables_.memo->enemy_types(load) : load();
    return *enemy_types_;
}

std::vector<BlockInput> BakeInputs::used() const {
    std::vector<BlockInput> list;
    list.reserve(used_.size());
    for (const std::pair<const std::string, std::string>& entry : used_) {
        list.push_back(BlockInput{entry.first, entry.second});
    }
    return list;
}

void BakeInputs::clear_used() { used_.clear(); }

std::optional<std::vector<std::uint8_t>> BakeInputs::read(
    const std::string& name) {
    const std::shared_ptr<const BakeMemo::Input> input = hashed(name);
    md5_[name] = input->md5;
    used_[name] = input->md5;
    return input->bytes;
}

std::string BakeInputs::md5_of(const std::string& name) {
    const auto found = md5_.find(name);
    if (found != md5_.end()) {
        return found->second;
    }

    const std::string md5 = hashed(name)->md5;
    md5_[name] = md5;
    return md5;
}

std::shared_ptr<const BakeMemo::Input> BakeInputs::hashed(
    const std::string& name) {
    const auto read = [this, &name] {
        BakeMemo::Input input;
        input.bytes = read_raw(name);
        if (input.bytes) {
            input.md5 = formats::md5_hex(formats::ByteSpan(*input.bytes));
        }
        return input;
    };
    if (tables_.memo) {
        return tables_.memo->input(name, read);
    }
    return std::make_shared<const BakeMemo::Input>(read());
}

formats::MapFile BakeInputs::with_layer(int number, formats::MapFile map) {
    const std::string layer = data_.layer_name(number);
    try {
        const std::optional<mods::MapLayer> found =
            mods::MapLayers::find(tables_.layers.get(), layer);
        if (!found || found->is_empty()) {
            return map;
        }

        formats::MapFile edited = found->apply(number, map);
        read(std::string(layer_prefix) + layer);
        return edited;
    } catch (const mods::MapLayerException& error) {
        char tag[16];
        std::snprintf(tag, sizeof(tag), "MAP.%03d", number);
        retroeng::Log::warn(
            "Bake", mods::MapLayer::path_of(layer) + ": " + error.what() +
                        "; " + tag + " bakes as its DOS file");
        return map;
    }
}

/// What a block reads of the enemy type table, as text: per type its index,
/// model and segments (child type, offset, angles). Only the types a DOS marker
/// can name (the table's own ids) and their segments: a mod robot under a new
/// id is placed only by a map layer, whose edits are an input of their own, so
/// adding one keeps every block.
std::vector<std::uint8_t> BakeInputs::enemy_geometry() {
    const std::vector<formats::EnemyType>& types = load_enemy_types();
    const skynet::data::TableFile<std::vector<formats::EnemyType>> shipped_table =
        skynet::data::GameTables::load(
            skynet::data::table_names::enemy_types,
            skynet::data::table_schemas::enemy_types(), tables_.mods.get());
    const int shipped = static_cast<int>(shipped_table.rows.size());
    const int base =
        std::min(shipped, static_cast<int>(types.size()));

    std::set<int> reached;
    for (int i = 0; i < base; ++i) {
        reached.insert(i);
    }

    std::vector<int> work(reached.begin(), reached.end());
    while (!work.empty()) {
        const int type = work.back();
        work.pop_back();
        for (const formats::EnemySegment& segment :
             types[static_cast<std::size_t>(type)].segments) {
            if (segment.child_type >= 0 &&
                segment.child_type < static_cast<int>(types.size()) &&
                reached.insert(segment.child_type).second) {
                work.push_back(segment.child_type);
            }
        }
    }

    std::string text;
    for (int i : reached) {
        const formats::EnemyType& type = types[static_cast<std::size_t>(i)];
        append_number(text, type.index);
        text += ' ';
        text += type.model_file;
        for (const formats::EnemySegment& segment : type.segments) {
            append_number(text, segment.child_type);
            text += ' ';
            append_number(text, segment.x);
            text += ' ';
            append_number(text, segment.y);
            text += ' ';
            append_number(text, segment.z);
            text += ' ';
            append_number(text, segment.pitch);
            text += ' ';
            append_number(text, segment.yaw);
            text += ' ';
            append_number(text, segment.roll);
        }
        text += '\n';
    }
    return std::vector<std::uint8_t>(text.begin(), text.end());
}

std::optional<std::vector<std::uint8_t>> BakeInputs::read_raw(
    const std::string& name) {
    if (starts_with(name, model_prefix)) {
        const std::string file = name.substr(std::strlen(model_prefix));
        if (formats::BsaArchive* objects = archive("MDMDOBJS.BSA")) {
            if (std::optional<std::vector<std::uint8_t>> bytes =
                    objects->read(file)) {
                return bytes;
            }
        }
        if (formats::BsaArchive* enemies = archive("MDMDENMS.BSA")) {
            return enemies->read(file);
        }
        return std::nullopt;
    }

    if (starts_with(name, robot_prefix)) {
        const std::string file = name.substr(std::strlen(robot_prefix));
        if (formats::BsaArchive* enemies = archive("MDMDENMS.BSA")) {
            if (std::optional<std::vector<std::uint8_t>> bytes =
                    enemies->read(file)) {
                return bytes;
            }
        }
        if (formats::BsaArchive* objects = archive("MDMDOBJS.BSA")) {
            return objects->read(file);
        }
        return std::nullopt;
    }

    if (starts_with(name, "MAP.")) {
        // A map the archive lacks may be a mod's (maps/MAP.NNN), read as the
        // map layers are.
        if (formats::BsaArchive* maps = archive(data_.map_archive())) {
            if (std::optional<std::vector<std::uint8_t>> bytes =
                    maps->read(name)) {
                return bytes;
            }
        }
        return mods::ModMaps::find(tables_.layers.get(),
                                   mods::ModMaps::map_of(name));
    }

    if (starts_with(name, layer_prefix)) {
        return mods::MapLayers::edit_bytes(
            tables_.layers.get(), name.substr(std::strlen(layer_prefix)));
    }

    // G6: the shipped light rows that reach a map, as text.
    if (starts_with(name, lights_prefix)) {
        const std::string text = lights::LampSpots::shipped_rows_of(
            data_.game(), std::atoi(name.c_str() + std::strlen(lights_prefix)));
        return std::vector<std::uint8_t>(text.begin(), text.end());
    }

    if (name == enemy_types_input()) {
        return enemy_geometry();
    }

    // A mod's terrain (maps/WLD.NNN) stands in for the data folder's, as the
    // map layers do.
    const int wld = mods::MapTerrains::map_of(name);
    if (wld >= 0) {
        if (std::optional<std::vector<std::uint8_t>> terrain =
                mods::MapTerrains::find(tables_.layers.get(), wld)) {
            return terrain;
        }
    }

    if (name == palette) {
        return data_.palette_bytes();
    }
    if (name == transfrm) {
        if (formats::BsaArchive* briefing = archive("MDMDBRIF.BSA")) {
            return briefing->read("TRANSFRM.PRS");
        }
        return std::nullopt;
    }
    return data_.read_loose(name);
}

formats::BsaArchive* BakeInputs::archive(const std::string& name) {
    const std::string key = lower(name);
    const auto found = archives_.find(key);
    if (found != archives_.end()) {
        return found->second.get();
    }

    // Shared with the other maps while the bake holds the data.
    std::shared_ptr<formats::BsaArchive> opened = data_.shared_archive(name);
    formats::BsaArchive* raw = opened.get();
    archives_[key] = std::move(opened);
    return raw;
}

}  // namespace skynet::baking
