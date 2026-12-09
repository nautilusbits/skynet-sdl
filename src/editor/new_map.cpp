// Port of SkyNet.Edit/NewMap.cs: File > New Map writes a MAP.NNN and, outdoors,
// its WLD.NNN into a folder mod.

#include "editor/new_map.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <limits>
#include <stdexcept>
#include <string_view>
#include <system_error>

#include "retroeng/core/virtual_file_system.h"
#include "retroeng/core/mod_manifest.h"
#include "editor/terrain_noise.h"
#include "formats/bsa.h"
#include "formats/game_data.h"
#include "formats/map_file.h"
#include "formats/wld_file.h"
#include "audio/music_tracks.h"
#include "world/behaviour/act_rules.h"
#include "assets/mods/map_terrains.h"
#include "assets/mods/mod_maps.h"

namespace skynet::editor {
namespace {

constexpr int start_marker = 0;
constexpr int facing_marker = 1;
constexpr int last_spawn_marker = 99;
constexpr int facing_step = 256;
/// A marker stands 16 units over its ground (DOS: ground = -(y + 16)).
constexpr int marker_lift = 16;
constexpr int pad_eye_lift = 60;
constexpr int cells_per_map_cell = 4;
constexpr double noise_scale = 1.0 / 24.0;
constexpr int noise_octaves = 4;

std::string map_label(int number) {
    char text[24];
    std::snprintf(text, sizeof text, "MAP.%03d", number);
    return text;
}

/// Marker types 2-8 and 30-39 inside the spawn range mean other things
/// (docs/formats/map.md).
bool is_reserved(int type) {
    return (type >= 2 && type <= 8) || (type >= 30 && type <= 39);
}

int room_of(const NewMapSpec& spec, formats::GameKind game) {
    return spec.room > 0 ? spec.room : NewMaps::default_room(game);
}

/// The ground: every corner at the flat height with the chosen tile; a
/// generated field swings round it in value noise, flat within
/// NewMaps::flat_radius of `keep`.
formats::WldFile ground_of(const NewMapSpec& spec,
                           const std::vector<std::pair<int, int>>& keep) {
    formats::WldFile ground = formats::WldFile::create(spec.size, spec.size);
    std::vector<std::uint8_t>& tiles = ground.layer(formats::WldLayer::Tile);
    std::fill(tiles.begin(), tiles.end(),
              static_cast<std::uint8_t>(spec.tile));
    std::vector<std::uint8_t>& heights = ground.layer(formats::WldLayer::Height);
    std::fill(heights.begin(), heights.end(),
              static_cast<std::uint8_t>(spec.height));
    if (spec.terrain != TerrainStart::Generated) {
        return ground;
    }

    const int top =
        static_cast<int>(formats::WldTerrain::height_curve().size()) - 1;
    for (int row = 0; row < ground.height(); ++row) {
        for (int col = 0; col < ground.width(); ++col) {
            const double x = col * formats::WldTerrain::world_per_cell;
            const double z = (ground.height() - row) *
                             formats::WldTerrain::world_per_cell;
            double nearest = std::numeric_limits<double>::max();
            for (const auto& point : keep) {
                nearest = std::min(
                    nearest,
                    std::hypot(point.first - x, point.second - z));
            }
            const double weight =
                std::clamp((nearest - NewMaps::flat_radius) /
                               NewMaps::flat_radius,
                           0.0, 1.0);
            const double swing =
                TerrainNoise::fractal(
                    spec.seed, col * noise_scale, row * noise_scale,
                    noise_octaves) *
                NewMaps::generated_swing * weight;
            heights[static_cast<std::size_t>(row) * ground.width() + col] =
                static_cast<std::uint8_t>(std::clamp(
                    spec.height + static_cast<int>(std::nearbyint(swing)), 0,
                    top));
        }
    }

    return ground;
}

/// Adds the map's end at (x, floor, z) (DOS units); the index of the doorway
/// record, -1 none.
int end_of(std::vector<formats::MapRecord>& records, MapEnd end, int next,
           int x, int floor, int z) {
    switch (end) {
        case MapEnd::Doorway: {
            formats::MapRecord doorway;
            doorway.variant = formats::MapEntityVariant::Sprite;
            doorway.x = x;
            doorway.y = floor;
            doorway.z = z;
            doorway.sprite = NewMaps::doorway_sprite;
            doorway.param16 = next;
            doorway.act = behaviour::ActRules::exit_act;
            records.push_back(doorway);
            return static_cast<int>(records.size()) - 1;
        }
        case MapEnd::Objective: {
            // The pad (0xF1, armed) flips the objective record (a dark light:
            // drawn as nothing).
            formats::MapRecord pad;
            pad.variant = formats::MapEntityVariant::Sprite;
            pad.x = x;
            pad.y = floor - pad_eye_lift;
            pad.z = z;
            pad.sprite = NewMaps::doorway_sprite;
            pad.state = 1;
            pad.act = behaviour::ActRules::prox_chain_a;
            pad.next = static_cast<int>(records.size()) + 1;
            records.push_back(pad);

            formats::MapRecord light;
            light.variant = formats::MapEntityVariant::Light;
            light.x = x;
            light.y = floor - pad_eye_lift;
            light.z = z;
            light.act = behaviour::ActRules::objective_first;
            records.push_back(light);
            return -1;
        }
        case MapEnd::None:
            break;
    }
    return -1;
}

NewMapFiles outdoor(const NewMapSpec& spec, MapEnd end, int next) {
    const int side =
        spec.size * static_cast<int>(formats::WldTerrain::world_per_cell);
    const int x = side / 2;
    const int z = side / 2 - NewMaps::end_distance / 2;
    const int end_z = z + NewMaps::end_distance;
    const formats::WldFile ground =
        ground_of(spec, {{x, z}, {x, end_z}});
    const int floor = -static_cast<int>(
        formats::WldTerrain::height_curve()[static_cast<std::size_t>(
            spec.height)]);

    std::vector<formats::MapRecord> records;
    records.push_back(
        formats::MapRecord::marker(start_marker, x, floor - marker_lift, z));
    records.push_back(formats::MapRecord::marker(
        facing_marker, x, floor - marker_lift, z + facing_step));
    formats::MapRecord maptype = formats::MapRecord::marker(
        audio::MusicTracks::map_type_marker, x, floor - marker_lift,
        z - facing_step);
    maptype.param16 = spec.map_type;
    records.push_back(maptype);

    const int doorway = end_of(records, end, next, x, floor, end_z);
    const int grid = spec.size / cells_per_map_cell;
    const formats::MapWriteResult written = formats::MapWriter::write(
        grid, grid, formats::MapSetting::Outdoor, {}, records);
    return NewMapFiles{
        spec.number, written.bytes, ground.write(),
        doorway >= 0 ? written.offsets[static_cast<std::size_t>(doorway)]
                     : -1};
}

NewMapFiles interior(const formats::GameData& data, const NewMapSpec& spec,
                     MapEnd end, int next) {
    const int room_number = room_of(spec, data.game());
    const std::optional<formats::MapFile> room = data.load_map(room_number);
    if (!room) {
        throw std::runtime_error(map_label(room_number) + " does not load");
    }

    // The room: its meshes (walls and props) without acts, links or hit points,
    // under their own names.
    std::vector<std::string> names;
    std::vector<formats::MapRecord> records;
    for (const formats::MapEntity& entity : room->entities()) {
        if (entity.variant() != formats::MapEntityVariant::Mesh) {
            continue;
        }
        const std::string name = room->entity_name(entity);
        if (name.empty()) {
            continue;
        }
        auto found = std::find(names.begin(), names.end(), name);
        int index = static_cast<int>(found - names.begin());
        if (found == names.end()) {
            names.push_back(name);
            index = static_cast<int>(names.size()) - 1;
        }

        formats::MapRecord record;
        record.variant = formats::MapEntityVariant::Mesh;
        record.x = entity.x;
        record.y = entity.y;
        record.z = entity.z;
        record.pitch = entity.pitch;
        record.yaw = entity.yaw;
        record.roll = entity.roll;
        record.name_index = index;
        records.push_back(record);
    }

    // The start as the room has it; the end at the spawn marker farthest from
    // it.
    std::vector<const formats::MapEntity*> spawns;
    for (const formats::MapEntity& entity : room->entities()) {
        if (entity.is_marker() && entity.marker_type >= start_marker &&
            entity.marker_type <= last_spawn_marker &&
            !is_reserved(entity.marker_type)) {
            spawns.push_back(&entity);
        }
    }

    const formats::MapEntity* start = nullptr;
    for (const formats::MapEntity* spawn : spawns) {
        if (spawn->marker_type == start_marker) {
            start = spawn;
            break;
        }
    }
    if (start == nullptr) {
        throw std::runtime_error(map_label(room_number) +
                                 " has no start marker");
    }
    const formats::MapEntity* facing = start;
    for (const formats::MapEntity* spawn : spawns) {
        if (spawn->marker_type == facing_marker) {
            facing = spawn;
            break;
        }
    }

    records.push_back(
        formats::MapRecord::marker(start_marker, start->x, start->y, start->z));
    records.push_back(formats::MapRecord::marker(facing_marker, facing->x,
                                                 facing->y, facing->z));
    formats::MapRecord maptype = formats::MapRecord::marker(
        audio::MusicTracks::map_type_marker, start->x, start->y,
        start->z);
    maptype.param16 = spec.map_type;
    records.push_back(maptype);

    // The first spawn at the greatest distance from the start (as MaxBy).
    const formats::MapEntity* far = spawns.front();
    long long best = -1;
    for (const formats::MapEntity* spawn : spawns) {
        const long long dx =
            static_cast<long long>(spawn->x) - start->x;
        const long long dz =
            static_cast<long long>(spawn->z) - start->z;
        const long long distance = dx * dx + dz * dz;
        if (distance > best) {
            best = distance;
            far = spawn;
        }
    }

    const int doorway = end_of(records, end, next, far->x,
                               far->y + marker_lift, far->z);
    const formats::MapWriteResult written = formats::MapWriter::write(
        room->grid_width(), room->grid_height(),
        formats::MapSetting::Interior, names, records);
    return NewMapFiles{
        spec.number, written.bytes, std::nullopt,
        doorway >= 0 ? written.offsets[static_cast<std::size_t>(doorway)]
                     : -1};
}

/// A JSON string's contents as System.Text.Json's default encoder writes them
/// (the HTML-sensitive characters escaped too).
std::string json_encoded(std::string_view text) {
    std::string out;
    for (const unsigned char c : text) {
        switch (c) {
            case '"':
                out += "\\\"";
                break;
            case '\\':
                out += "\\\\";
                break;
            case '\b':
                out += "\\b";
                break;
            case '\f':
                out += "\\f";
                break;
            case '\n':
                out += "\\n";
                break;
            case '\r':
                out += "\\r";
                break;
            case '\t':
                out += "\\t";
                break;
            default:
                if (c < 0x20 || c == '<' || c == '>' || c == '&' || c == '\'' ||
                    c == '+' || c == '`') {
                    char escaped[8];
                    std::snprintf(escaped, sizeof escaped, "\\u%04x", c);
                    out += escaped;
                } else {
                    out += static_cast<char>(c);
                }
                break;
        }
    }
    return out;
}

}  // namespace

int NewMaps::default_room(formats::GameKind game) {
    return game == formats::GameKind::FutureShock ? 11 : 211;
}

std::set<int> NewMaps::taken(const formats::GameData& data,
                             const retroeng::VirtualFileSystem* mods) {
    std::set<int> result;
    const std::unique_ptr<formats::BsaArchive> archive =
        data.open_map_archive();
    if (archive) {
        for (const formats::BsaEntry& entry : archive->entries()) {
            const int number = mods::ModMaps::map_of(entry.name);
            if (number >= 0) {
                result.insert(number);
            }
        }
    }
    for (const int number : mods::ModMaps::numbers(mods)) {
        result.insert(number);
    }
    return result;
}

int NewMaps::first_free(const std::set<int>& taken) {
    for (int number = mods::ModMaps::first_new;
         number <= mods::ModMaps::last_new; ++number) {
        if (taken.count(number) == 0) {
            return number;
        }
    }
    return -1;
}

std::optional<std::string> NewMaps::refuse(const NewMapSpec& spec,
                                           const formats::GameData& data,
                                           const std::set<int>& taken) {
    if (spec.number < mods::ModMaps::first_new ||
        spec.number > mods::ModMaps::last_new) {
        return map_label(spec.number) + ": new maps take " +
               std::to_string(mods::ModMaps::first_new) + "-" +
               std::to_string(mods::ModMaps::last_new) +
               " (free in SkyNET and Future Shock)";
    }

    if (taken.count(spec.number) != 0) {
        return map_label(spec.number) + " exists (the data or a mod has it)";
    }

    if (spec.setting == formats::MapSetting::Interior) {
        const int room = room_of(spec, data.game());
        const std::optional<formats::MapFile> map = data.load_map(room);
        return map && !map->is_outdoor()
                   ? std::nullopt
                   : std::optional<std::string>(map_label(room) +
                                                " is not an interior to copy");
    }

    if (spec.size <= 0 ||
        spec.size % formats::WldFile::chunk_cells != 0) {
        return "size " + std::to_string(spec.size) + ": a multiple of " +
               std::to_string(formats::WldFile::chunk_cells);
    }

    if (spec.height < 0 ||
        spec.height >=
            static_cast<int>(formats::WldTerrain::height_curve().size()) ||
        spec.tile < 0 || spec.tile >= tile_count) {
        return "height 0-127, tile 0-63";
    }

    return formats::WldTerrain::parse(ground_of(spec, {}).write())
               ? std::nullopt
               : std::optional<std::string>(
                     "size " + std::to_string(spec.size) + ": the game reads " +
                     std::to_string(formats::WldTerrain::grid_w) + " x " +
                     std::to_string(formats::WldTerrain::grid_h) +
                     " ground only");
}

NewMapFiles NewMaps::build(const formats::GameData& data,
                           const NewMapSpec& spec, MapEnd end, int next) {
    return spec.setting == formats::MapSetting::Outdoor
               ? outdoor(spec, end, next)
               : interior(data, spec, end, next);
}

std::vector<std::string> NewMaps::write(const std::string& mod_folder,
                                        const NewMapFiles& files) {
    std::vector<std::string> written = begin(mod_folder);
    write_file(mod_folder, mods::ModMaps::path_of(files.number),
               files.map, written);
    if (files.wld) {
        write_file(mod_folder, mods::MapTerrains::path_of(files.number),
                   *files.wld, written);
    }

    return written;
}

std::vector<std::string> NewMaps::begin(const std::string& mod_folder) {
    std::vector<std::string> written;
    std::error_code error;
    std::filesystem::create_directories(
        std::filesystem::path(mod_folder) / "maps", error);
    const std::filesystem::path info =
        std::filesystem::path(mod_folder) / retroeng::ModManifest::file_name;
    if (!std::filesystem::exists(info, error)) {
        std::string folder = mod_folder;
        while (!folder.empty() && (folder.back() == '/' || folder.back() == '\\')) {
            folder.pop_back();
        }
        const std::string name =
            std::filesystem::path(folder).filename().string();
        const std::string json = "{\n  \"name\": \"" + json_encoded(name) +
                                 "\"\n}\n";
        write_file(mod_folder, retroeng::ModManifest::file_name,
                   std::vector<std::uint8_t>(json.begin(), json.end()),
                   written);
    }

    return written;
}

void NewMaps::write_file(const std::string& mod_folder,
                         const std::string& path,
                         const std::vector<std::uint8_t>& bytes,
                         std::vector<std::string>& written) {
    std::error_code error;
    const std::filesystem::path full =
        std::filesystem::path(mod_folder) / path;
    if (!full.parent_path().empty()) {
        std::filesystem::create_directories(full.parent_path(), error);
    }

    const std::filesystem::path temp = full.string() + ".tmp";
    {
        std::ofstream out(temp, std::ios::binary | std::ios::trunc);
        out.write(reinterpret_cast<const char*>(bytes.data()),
                  static_cast<std::streamsize>(bytes.size()));
        out.close();
        if (!out) {
            throw std::runtime_error("cannot write " + full.string());
        }
    }

    std::filesystem::remove(full, error);
    error.clear();
    std::filesystem::rename(temp, full, error);
    if (error) {
        throw std::runtime_error("cannot write " + full.string() + ": " +
                                 error.message());
    }
    written.push_back(path);
}

}  // namespace skynet::editor
