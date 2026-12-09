#include "formats/map_file.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <utility>

namespace skynet::formats {
namespace {

constexpr double tau = 6.283185307179586476925286766559;

std::int32_t s32(ByteSpan bytes, std::int64_t offset) {
    if (offset < 0 ||
        static_cast<std::uint64_t>(offset) + 4 > bytes.size) {
        return 0;
    }
    return read_i32(bytes, static_cast<std::size_t>(offset));
}

std::uint32_t u32(ByteSpan bytes, std::int64_t offset) {
    if (offset < 0 ||
        static_cast<std::uint64_t>(offset) + 4 > bytes.size) {
        return 0;
    }
    return read_u32(bytes, static_cast<std::size_t>(offset));
}

int u16(ByteSpan bytes, std::int64_t offset) {
    if (offset < 0 ||
        static_cast<std::uint64_t>(offset) + 2 > bytes.size) {
        return 0;
    }
    return read_u16(bytes, static_cast<std::size_t>(offset));
}

bool is_alnum(std::uint8_t c) {
    return (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') ||
           (c >= 'a' && c <= 'z');
}

MapLinkRecord link_at(ByteSpan bytes, int link) {
    MapLinkRecord record;
    record.offset = link;
    record.destroy_type = bytes[static_cast<std::size_t>(link)];
    record.destroy_param = read_i16(bytes, static_cast<std::size_t>(link) + 1);
    record.unknown3 = read_u16(bytes, static_cast<std::size_t>(link) + 3);
    record.next = s32(bytes, link + 5);
    record.act_type = bytes[static_cast<std::size_t>(link) + 9];
    return record;
}

}  // namespace

bool MapEntity::is_marker() const {
    return sprite_bank() == MapFile::marker_bank;
}

double MapEntity::pitch_radians() const {
    return MapFile::angle_radians(pitch);
}
double MapEntity::yaw_radians() const {
    return MapFile::angle_radians(yaw);
}
double MapEntity::roll_radians() const {
    return MapFile::angle_radians(roll);
}

double MapFile::angle_radians(int angle) {
    return (angle & 0x7FF) * tau / 2048.0;
}

int MapFile::block_length(int flags) {
    switch (flags & 3) {
    case 1:
        return 48;
    case 2:
        return 35;
    default:
        return 36;
    }
}

int MapFile::sub_record_length(int flags) {
    switch (flags & 3) {
    case 1:
        return 23;
    case 2:
        return 10;
    case 3:
        return 11;
    default:
        return 0;
    }
}

MapFile::MapFile(std::vector<std::uint8_t> header, int grid_width,
                 int grid_height,
                 std::shared_ptr<const std::vector<std::uint32_t>> grid,
                 std::vector<std::string> names,
                 std::map<int, MapDefault> defaults,
                 std::vector<MapEntity> entities, std::vector<int> skipped,
                 bool walk_cut)
    : header_(std::move(header)),
      word0_(read_u32(ByteSpan{header_}, 0)),
      grid_width_(grid_width),
      grid_height_(grid_height),
      outdoor_flag_(read_u32(ByteSpan{header_}, outdoor_flag_offset)),
      grid_(std::move(grid)),
      names_(std::move(names)),
      defaults_(std::move(defaults)),
      entities_(std::move(entities)),
      skipped_offsets_(std::move(skipped)),
      walk_cut_(walk_cut) {
    by_offset_.reserve(entities_.size());
    for (std::size_t i = 0; i < entities_.size(); ++i) {
        by_offset_[entities_[i].file_offset] = i;
    }
}

std::uint32_t MapFile::cell_head(int cx, int cz) const {
    if (cx < 0 || cz < 0 || cx >= grid_width_ || cz >= grid_height_) {
        return 0;
    }
    return (*grid_)[static_cast<std::size_t>(cz) *
                        static_cast<std::size_t>(grid_width_) +
                    static_cast<std::size_t>(cx)];
}

const MapEntity* MapFile::try_get_entity_at(int file_offset) const {
    const auto found = by_offset_.find(file_offset);
    return found != by_offset_.end() ? &entities_[found->second] : nullptr;
}

std::string MapFile::entity_name(const MapEntity& entity) const {
    return entity.name_index >= 0 &&
                   static_cast<std::size_t>(entity.name_index) < names_.size()
               ? names_[static_cast<std::size_t>(entity.name_index)]
               : std::string();
}

MapFile MapFile::with(
    const std::vector<MapEntity>& entities,
    const std::optional<std::vector<std::string>>& names) const {
    std::unordered_set<int> keys;
    keys.reserve(entities.size());
    for (const MapEntity& entity : entities) {
        if (!keys.insert(entity.file_offset).second) {
            throw std::invalid_argument("two entities share the key " +
                                        std::to_string(entity.file_offset));
        }
    }
    return MapFile(header_, grid_width_, grid_height_, grid_,
                   names ? *names : names_, defaults_, entities,
                   skipped_offsets_, walk_cut_);
}

std::optional<MapFile> MapFile::parse(ByteSpan bytes) {
    if (bytes.size < static_cast<std::size_t>(grid_offset)) {
        return std::nullopt;
    }
    if (u32(bytes, 12) != grid_offset ||
        u32(bytes, 16) != header_sentinel) {
        return std::nullopt;
    }

    const std::uint32_t grid_width = u32(bytes, 4);
    const std::uint32_t grid_height = u32(bytes, 8);
    if (grid_width == 0 || grid_height == 0 ||
        grid_width > max_grid_side || grid_height > max_grid_side) {
        return std::nullopt;
    }
    const int width = static_cast<int>(grid_width);
    const int height = static_cast<int>(grid_height);
    if (static_cast<std::int64_t>(grid_offset) +
            static_cast<std::int64_t>(width) * height * 4 >
        static_cast<std::int64_t>(bytes.size)) {
        return std::nullopt;
    }

    // Per-name defaults list.
    std::map<int, MapDefault> defaults;
    int node = s32(bytes, defaults_head_offset);
    for (int guard = 0;
         node > 0 &&
         static_cast<std::int64_t>(node) + 13 <=
             static_cast<std::int64_t>(bytes.size) &&
         guard < 4096;
         ++guard) {
        const int index = read_i16(bytes, static_cast<std::size_t>(node) + 4);
        const int default_link = s32(bytes, node + 6);
        std::optional<MapLinkRecord> record;
        if (default_link > 0 &&
            static_cast<std::int64_t>(default_link) + MapLinkRecord::size <=
                static_cast<std::int64_t>(bytes.size)) {
            record = link_at(bytes, default_link);
        }

        MapDefault entry;
        entry.node_offset = node;
        entry.name_index = index;
        entry.link_offset = default_link;
        entry.hit_points =
            read_u16(bytes, static_cast<std::size_t>(node) + 10);
        entry.state_byte = bytes[static_cast<std::size_t>(node) + 12];
        entry.link = record;
        defaults[index] = entry;
        node = s32(bytes, node);
    }

    auto grid = std::make_shared<std::vector<std::uint32_t>>(
        static_cast<std::size_t>(width) * static_cast<std::size_t>(height));
    for (std::size_t i = 0; i < grid->size(); ++i) {
        (*grid)[i] = read_u32(
            bytes, static_cast<std::size_t>(grid_offset) + i * 4);
    }

    std::vector<MapEntity> entities;
    std::vector<int> skipped;
    std::unordered_set<std::int64_t> visited;
    const int max_blocks = static_cast<int>(bytes.size) / block_min;

    for (int cz = 0; cz < height; ++cz) {
        for (int cx = 0; cx < width; ++cx) {
            const std::size_t cell =
                static_cast<std::size_t>(cz) * static_cast<std::size_t>(width) +
                static_cast<std::size_t>(cx);
            std::int64_t offset = (*grid)[cell];
            int safety = 0;
            while (offset != 0 && offset != 0xFFFFFFFF &&
                   offset != 0xFFFFFFFE &&
                   offset + block_min <=
                       static_cast<std::int64_t>(bytes.size) &&
                   safety < max_chain_length) {
                if (visited.find(offset) != visited.end() ||
                    static_cast<int>(visited.size()) >= max_blocks) {
                    break;
                }
                visited.insert(offset);
                ++safety;

                const int eo = static_cast<int>(offset);
                const std::uint32_t next = read_u32(
                    bytes, static_cast<std::size_t>(eo));
                const std::uint8_t flags =
                    bytes[static_cast<std::size_t>(eo) + 20];
                // The last block is often a 36-byte variant-3 record heading
                // its chain: bound each block by its own length, never a flat 48.
                if (static_cast<std::int64_t>(eo) + block_length(flags) >
                    static_cast<std::int64_t>(bytes.size)) {
                    break;
                }
                if ((flags & 0x08) != 0) {
                    skipped.push_back(eo);
                    if (next == static_cast<std::uint32_t>(eo)) {
                        break;
                    }
                    offset = next;
                    continue;
                }

                entities.push_back(
                    read_entity(bytes, eo, cx, cz, flags, next, defaults));
                if (next == static_cast<std::uint32_t>(eo)) {
                    break;
                }
                offset = next;
            }
        }
    }

    const bool cut = static_cast<int>(visited.size()) >= max_blocks;
    std::vector<std::string> names = read_names(bytes, entities);
    return MapFile(bytes.slice(0, grid_offset).to_vector(), width, height,
                   std::move(grid), std::move(names), std::move(defaults),
                   std::move(entities), std::move(skipped), cut);
}

MapEntity MapFile::read_entity(ByteSpan bytes, int eo, int cx, int cz,
                               std::uint8_t flags, std::uint32_t next,
                               const std::map<int, MapDefault>& defaults) {
    std::int64_t sub_offset = read_u32(
        bytes, static_cast<std::size_t>(eo) + 21);
    if (sub_offset <= 0 ||
        sub_offset + 16 > static_cast<std::int64_t>(bytes.size)) {
        sub_offset = static_cast<std::int64_t>(eo) + head_length;
    }
    const int sub = static_cast<int>(sub_offset);
    const int sub_length = std::max(
        0, std::min(sub_record_length(flags),
                    static_cast<int>(bytes.size) - sub));

    MapEntity entity;
    int pitch = 0, yaw = 0, roll = 0, name_index = -1, hit_points = 0;
    int sub10 = 0, own = 0, link = 0;
    bool uses_defaults = false;
    std::optional<MapLinkRecord> record;
    int light = -1, light_enable = 0;
    int sprite = -1, marker = -1, enemy = -1, param16 = 0, param8 = 0;
    bool convoy = false;
    int state = 0, link_next = 0, act = 0;

    switch (flags & 3) {
    case 1:
        pitch = s32(bytes, sub);
        yaw = s32(bytes, sub + 4);
        roll = s32(bytes, sub + 8);
        name_index = u16(bytes, sub + 12);
        if (static_cast<std::int64_t>(sub) + 0x17 <=
            static_cast<std::int64_t>(bytes.size)) {
            hit_points = u16(bytes, sub + 0x0E);
            sub10 = u16(bytes, sub + 0x10);
            state = bytes[static_cast<std::size_t>(sub) + 0x12];
            own = link = s32(bytes, sub + 0x13);
            if (link < 1 && (flags & 0x40) == 0) {
                const auto found = defaults.find(name_index);
                if (found != defaults.end()) {
                    hit_points = found->second.hit_points;
                    state = found->second.state_byte;
                    link = found->second.link_offset;
                    uses_defaults = true;
                }
            }
            if (link > 0 &&
                static_cast<std::int64_t>(link) + MapLinkRecord::size <=
                    static_cast<std::int64_t>(bytes.size)) {
                record = link_at(bytes, link);
                act = record->act_type;
                link_next = record->next;
            }
        }
        break;
    case 2:
        light = u16(bytes, sub);
        light_enable = u16(bytes, sub + 8);
        if (static_cast<std::int64_t>(sub) + 8 <=
            static_cast<std::int64_t>(bytes.size)) {
            state = bytes[static_cast<std::size_t>(sub) + 2];
            act = bytes[static_cast<std::size_t>(sub) + 3];
            link_next = s32(bytes, sub + 4);
        }
        break;
    case 3:
        sprite = u16(bytes, sub);
        if (sprite >> 7 == marker_bank) {
            marker = sprite & 0x7F;
            const int t =
                sub + 10 < static_cast<int>(bytes.size)
                    ? bytes[static_cast<std::size_t>(sub) + 10]
                    : 0;
            enemy = t & 0x7F;
            convoy = (t & 0x80) != 0;
        }
        param16 = u16(bytes, sub + 2);
        param8 = sub + 4 < static_cast<int>(bytes.size)
                     ? bytes[static_cast<std::size_t>(sub) + 4]
                     : 0;
        if (static_cast<std::int64_t>(sub) + 11 <=
            static_cast<std::int64_t>(bytes.size)) {
            state = bytes[static_cast<std::size_t>(sub) + 5];
            link_next = s32(bytes, sub + 6);
            act = bytes[static_cast<std::size_t>(sub) + 10];
        }
        break;
    default:
        break;
    }

    entity.file_offset = eo;
    entity.cell_x = cx;
    entity.cell_z = cz;
    entity.x = s32(bytes, eo + 8);
    entity.y = s32(bytes, eo + 12);
    entity.z = s32(bytes, eo + 16);
    entity.flags = flags;
    entity.next_in_cell = next;
    entity.word4 = read_u32(bytes, static_cast<std::size_t>(eo) + 4);
    entity.sub_record_offset = sub;
    entity.block = bytes.slice(eo, block_length(flags)).to_vector();
    entity.sub_record =
        bytes.slice(static_cast<std::size_t>(sub),
                   static_cast<std::size_t>(sub_length))
            .to_vector();
    entity.pitch = pitch;
    entity.yaw = yaw;
    entity.roll = roll;
    entity.name_index = name_index;
    entity.hit_points = hit_points;
    entity.sub10 = sub10;
    entity.own_link_offset = own;
    entity.link_offset = link;
    entity.link = record;
    entity.uses_defaults = uses_defaults;
    entity.light_intensity = light;
    entity.light_enable = light_enable;
    entity.sprite_index = sprite;
    entity.marker_type = marker;
    entity.enemy_type = enemy;
    entity.convoy = convoy;
    entity.param16 = param16;
    entity.param8 = param8;
    entity.state_byte = state;
    entity.link_next = link_next;
    entity.act_type = act;
    return entity;
}

std::vector<std::string> MapFile::read_names(
    ByteSpan bytes, const std::vector<MapEntity>& entities) {
    int count = 0;
    for (const MapEntity& entity : entities) {
        if (entity.variant() == MapEntityVariant::Mesh &&
            entity.name_index >= 0 && entity.name_index < 1024) {
            count = std::max(count, entity.name_index + 1);
        }
    }

    std::vector<std::string> names;
    names.reserve(static_cast<std::size_t>(count));
    int offset = names_offset;
    for (int i = 0; i < count && offset + name_length <= grid_offset;
         ++i, offset += name_length) {
        names.push_back(slot_name(
            bytes.slice(static_cast<std::size_t>(offset), name_length)));
    }
    return names;
}

std::string MapFile::slot_name(ByteSpan slot) {
    if (slot.size == 0 || !is_alnum(slot[0])) {
        return {};
    }

    std::size_t length = 0;
    for (; length < slot.size && slot[length] != 0; ++length) {
        const std::uint8_t c = slot[length];
        if (!is_alnum(c) && c != '_' && c != '-' && c != '.') {
            return {};
        }
    }
    return std::string(reinterpret_cast<const char*>(slot.data), length);
}

}  // namespace skynet::formats
