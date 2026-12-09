#include "formats/map_writer.h"

#include <algorithm>
#include <cstdint>
#include <map>
#include <numeric>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace skynet::formats {
namespace {

constexpr std::uint32_t chain_end = 0xFFFFFFFF;
constexpr std::uint32_t outdoor_flag = 1;
constexpr std::uint32_t interior_flag = 2;
constexpr std::uint8_t actor_flag = 0x40;

void write_u32(std::vector<std::uint8_t>& bytes, std::size_t at,
               std::uint32_t value) {
    bytes[at] = static_cast<std::uint8_t>(value);
    bytes[at + 1] = static_cast<std::uint8_t>(value >> 8);
    bytes[at + 2] = static_cast<std::uint8_t>(value >> 16);
    bytes[at + 3] = static_cast<std::uint8_t>(value >> 24);
}

void write_u16(std::vector<std::uint8_t>& bytes, std::size_t at, int value) {
    bytes[at] = static_cast<std::uint8_t>(value);
    bytes[at + 1] = static_cast<std::uint8_t>(static_cast<unsigned>(value) >> 8);
}

/// The cell index a record belongs to, in rows of cells: cz * width + cx.
int cell_index(const MapRecord& record, int width, int height) {
    const int cx = record.x >> MapWriter::cell_shift;
    const int cz = record.z >> MapWriter::cell_shift;
    if (cx < 0 || cz < 0 || cx >= width || cz >= height) {
        throw std::invalid_argument(
            "record at " + std::to_string(record.x) + ", " +
            std::to_string(record.z) + " lies outside the " +
            std::to_string(width) + " x " + std::to_string(height) +
            " cell grid");
    }
    return cz * width + cx;
}

/// The bytes header() writes: count, grid size, signature words, names and the
/// outdoor flag.
void write_header(std::vector<std::uint8_t>& bytes, int width, int height,
                  MapSetting setting, const std::vector<std::string>& names,
                  int count) {
    write_u32(bytes, 0, static_cast<std::uint32_t>(count));
    write_u32(bytes, 4, static_cast<std::uint32_t>(width));
    write_u32(bytes, 8, static_cast<std::uint32_t>(height));
    write_u32(bytes, 12, static_cast<std::uint32_t>(MapFile::grid_offset));
    write_u32(bytes, 16, MapFile::header_sentinel);
    for (std::size_t n = 0; n < names.size(); ++n) {
        const std::string& name = names[n];
        if (static_cast<int>(name.size()) > MapFile::name_length) {
            throw std::invalid_argument("name \"" + name +
                                        "\" is longer than " +
                                        std::to_string(MapFile::name_length));
        }
        const std::size_t at =
            static_cast<std::size_t>(MapFile::names_offset) +
            n * static_cast<std::size_t>(MapFile::name_length);
        for (std::size_t i = 0; i < name.size(); ++i) {
            const auto c = static_cast<unsigned char>(name[i]);
            bytes[at + i] = c < 0x80 ? c : static_cast<std::uint8_t>('?');
        }
    }
    write_u32(bytes, static_cast<std::size_t>(MapFile::outdoor_flag_offset),
              setting == MapSetting::Outdoor ? outdoor_flag : interior_flag);
}

int next_offset(const MapRecord& record, const std::vector<int>& offsets) {
    return record.next >= 0 &&
                   static_cast<std::size_t>(record.next) < offsets.size()
               ? offsets[static_cast<std::size_t>(record.next)]
               : 0;
}

/// One block: the 25-byte head, then the variant's sub-record.
void write_block(std::vector<std::uint8_t>& bytes, int at,
                 const MapRecord& record, std::uint32_t next_in_cell,
                 int next, int link) {
    const auto flags = static_cast<std::uint8_t>(
        static_cast<int>(record.variant) | (record.actor ? actor_flag : 0));
    write_u32(bytes, static_cast<std::size_t>(at), next_in_cell);
    write_u32(bytes, static_cast<std::size_t>(at) + 4, chain_end);
    write_u32(bytes, static_cast<std::size_t>(at) + 8,
              static_cast<std::uint32_t>(record.x));
    write_u32(bytes, static_cast<std::size_t>(at) + 12,
              static_cast<std::uint32_t>(record.y));
    write_u32(bytes, static_cast<std::size_t>(at) + 16,
              static_cast<std::uint32_t>(record.z));
    bytes[static_cast<std::size_t>(at) + 20] = flags;
    const int sub = at + MapFile::head_length;
    write_u32(bytes, static_cast<std::size_t>(at) + 21,
              static_cast<std::uint32_t>(sub));

    switch (record.variant) {
    case MapEntityVariant::Mesh:
        write_u32(bytes, static_cast<std::size_t>(sub),
                  static_cast<std::uint32_t>(record.pitch));
        write_u32(bytes, static_cast<std::size_t>(sub) + 4,
                  static_cast<std::uint32_t>(record.yaw));
        write_u32(bytes, static_cast<std::size_t>(sub) + 8,
                  static_cast<std::uint32_t>(record.roll));
        write_u16(bytes, static_cast<std::size_t>(sub) + 0x0C,
                  record.name_index);
        write_u16(bytes, static_cast<std::size_t>(sub) + 0x0E,
                  record.hit_points);
        bytes[static_cast<std::size_t>(sub) + 0x12] =
            static_cast<std::uint8_t>(record.state);
        write_u32(bytes, static_cast<std::size_t>(sub) + 0x13,
                  static_cast<std::uint32_t>(link));
        break;
    case MapEntityVariant::Light:
        write_u16(bytes, static_cast<std::size_t>(sub), record.intensity);
        bytes[static_cast<std::size_t>(sub) + 2] =
            static_cast<std::uint8_t>(record.state);
        bytes[static_cast<std::size_t>(sub) + 3] =
            static_cast<std::uint8_t>(record.act);
        write_u32(bytes, static_cast<std::size_t>(sub) + 4,
                  static_cast<std::uint32_t>(next));
        write_u16(bytes, static_cast<std::size_t>(sub) + 8,
                  record.light_enable);
        break;
    case MapEntityVariant::Sprite:
        write_u16(bytes, static_cast<std::size_t>(sub), record.sprite);
        write_u16(bytes, static_cast<std::size_t>(sub) + 2, record.param16);
        bytes[static_cast<std::size_t>(sub) + 4] =
            static_cast<std::uint8_t>(record.param8);
        bytes[static_cast<std::size_t>(sub) + 5] =
            static_cast<std::uint8_t>(record.state);
        write_u32(bytes, static_cast<std::size_t>(sub) + 6,
                  static_cast<std::uint32_t>(next));
        bytes[static_cast<std::size_t>(sub) + 10] =
            static_cast<std::uint8_t>(record.act);
        break;
    default:
        break;
    }
}

/// A mesh's link record: destruction type 0, its next, its act.
void write_link(std::vector<std::uint8_t>& bytes, int at,
                const MapRecord& record, int next) {
    write_u32(bytes, static_cast<std::size_t>(at) + 5,
              static_cast<std::uint32_t>(next));
    bytes[static_cast<std::size_t>(at) + 9] =
        static_cast<std::uint8_t>(record.act);
}

}  // namespace

MapRecord MapRecord::marker(int type, int x, int y, int z) {
    MapRecord record;
    record.variant = MapEntityVariant::Sprite;
    record.x = x;
    record.y = y;
    record.z = z;
    record.sprite = (MapFile::marker_bank << MapWriter::sprite_bank_shift) | type;
    return record;
}

MapWriteResult MapWriter::write(int grid_width, int grid_height,
                                MapSetting setting,
                                const std::vector<std::string>& names,
                                const std::vector<MapRecord>& records) {
    if (grid_width <= 0 || grid_width > MapFile::max_grid_side ||
        grid_height <= 0 || grid_height > MapFile::max_grid_side) {
        throw std::invalid_argument(
            "grid " + std::to_string(grid_width) + " x " +
            std::to_string(grid_height) + ": each side 1-" +
            std::to_string(MapFile::max_grid_side));
    }
    if (static_cast<int>(names.size()) > max_names) {
        throw std::invalid_argument(
            std::to_string(names.size()) + " names: at most " +
            std::to_string(max_names));
    }

    // Blocks in cell order (rows of cells, then the records' own order): each
    // cell's chain is contiguous.
    std::vector<int> order(records.size());
    std::iota(order.begin(), order.end(), 0);
    std::vector<int> cells(records.size());
    for (std::size_t i = 0; i < records.size(); ++i) {
        cells[i] = cell_index(records[i], grid_width, grid_height);
    }
    std::stable_sort(order.begin(), order.end(),
                     [&cells](int a, int b) { return cells[a] < cells[b]; });

    MapWriteResult result;
    result.offsets.assign(records.size(), 0);
    int at = MapFile::grid_offset + grid_width * grid_height * 4;
    for (const int i : order) {
        result.offsets[static_cast<std::size_t>(i)] = at;
        at += MapFile::block_length(static_cast<int>(records[i].variant));
    }

    // Link records after the blocks, for the meshes that act or chain.
    std::map<int, int> links;
    for (const int i : order) {
        const MapRecord& record = records[static_cast<std::size_t>(i)];
        if (record.variant == MapEntityVariant::Mesh &&
            (record.act != 0 || record.next >= 0)) {
            links[i] = at;
            at += MapLinkRecord::size;
        }
    }

    result.bytes.assign(static_cast<std::size_t>(at), 0);
    write_header(result.bytes, grid_width, grid_height, setting, names,
                 static_cast<int>(records.size()));

    std::map<int, int> heads;
    for (std::size_t k = 0; k < order.size(); ++k) {
        const int i = order[k];
        const MapRecord& record = records[static_cast<std::size_t>(i)];
        const int cell = cells[static_cast<std::size_t>(i)];
        heads.emplace(cell, result.offsets[static_cast<std::size_t>(i)]);
        const bool same_cell =
            k + 1 < order.size() &&
            cells[static_cast<std::size_t>(order[k + 1])] == cell;
        const std::uint32_t same_cell_next =
            same_cell
                ? static_cast<std::uint32_t>(
                      result.offsets[static_cast<std::size_t>(order[k + 1])])
                : chain_end;
        const auto link = links.find(i);
        write_block(result.bytes,
                    result.offsets[static_cast<std::size_t>(i)], record,
                    same_cell_next, next_offset(record, result.offsets),
                    link != links.end() ? link->second : 0);
    }

    for (int cell = 0; cell < grid_width * grid_height; ++cell) {
        const auto head = heads.find(cell);
        write_u32(result.bytes,
                  static_cast<std::size_t>(MapFile::grid_offset) +
                      static_cast<std::size_t>(cell) * 4,
                  head != heads.end() ? static_cast<std::uint32_t>(head->second)
                                      : chain_end);
    }

    for (const auto& [i, offset] : links) {
        const MapRecord& record = records[static_cast<std::size_t>(i)];
        write_link(result.bytes, offset, record,
                   next_offset(record, result.offsets));
    }

    return result;
}

}  // namespace skynet::formats
