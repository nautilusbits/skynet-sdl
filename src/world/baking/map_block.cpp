// Port of SkyNet.Game/Baking/MapBlock.cs's file format (to_bytes/read/
// read_source).

#include "world/baking/map_block.h"

#include <cstring>
#include <map>
#include <stdexcept>
#include <utility>

#include "formats/bytes.h"

#include "world/baking/block_bytes.h"

namespace skynet::baking {
namespace {

using detail::BadCount;
using detail::ByteReader;
using detail::ByteWriter;
using detail::CutShort;

bool little_endian_host() {
    const std::uint16_t probe = 1;
    return *reinterpret_cast<const std::uint8_t*>(&probe) == 1;
}

std::string trim_tag(const std::string& tag) {
    std::string out = tag;
    while (!out.empty() && out.back() == ' ') {
        out.pop_back();
    }
    return out;
}

std::int64_t read_i64(formats::ByteSpan bytes, std::size_t at) {
    std::int64_t value = 0;
    std::memcpy(&value, bytes.data + at, sizeof(value));
    return value;
}

void write_tag(ByteWriter& w, const std::string& tag) {
    for (int i = 0; i < 4; ++i) {
        w.u8(static_cast<std::uint8_t>(tag[static_cast<std::size_t>(i)]));
    }
}

void write_strings(ByteWriter& w, const std::vector<std::string>& list) {
    w.i32(static_cast<std::int32_t>(list.size()));
    for (const std::string& text : list) {
        w.str(text);
    }
}

void write_vec3(ByteWriter& w, const Vec3& v) {
    w.f32(v.x);
    w.f32(v.y);
    w.f32(v.z);
}

void write_texture(ByteWriter& w, const TextureRef& texture) {
    w.i32(texture.bank);
    w.i32(texture.record);
    w.u8(texture.opaque ? 1 : 0);
}

void write_vertices(ByteWriter& w, const std::vector<Vertex>& vertices) {
    w.i32(static_cast<std::int32_t>(vertices.size()));
    if (!vertices.empty()) {
        w.raw(formats::ByteSpan(
            reinterpret_cast<const std::uint8_t*>(vertices.data()),
            vertices.size() * sizeof(Vertex)));
    }
}

void write_uints(ByteWriter& w, const std::vector<std::uint32_t>& values) {
    w.i32(static_cast<std::int32_t>(values.size()));
    if (!values.empty()) {
        w.raw(formats::ByteSpan(
            reinterpret_cast<const std::uint8_t*>(values.data()),
            values.size() * sizeof(std::uint32_t)));
    }
}

void write_buckets(ByteWriter& w, const std::vector<BlockBucket>& buckets) {
    w.i32(static_cast<std::int32_t>(buckets.size()));
    for (const BlockBucket& bucket : buckets) {
        w.u8(bucket.key.texture.has_value() ? 1 : 0);
        if (bucket.key.texture) {
            write_texture(w, *bucket.key.texture);
        }
        w.i32(bucket.key.flat);
        write_vertices(w, bucket.vertices);
        write_uints(w, bucket.indices);
        w.i32(static_cast<std::int32_t>(bucket.pieces.size()));
        for (const BlockPiece& piece : bucket.pieces) {
            w.i32(piece.cell_x);
            w.i32(piece.cell_z);
            w.i32(piece.first);
            w.i32(piece.count);
            write_vec3(w, piece.min);
            write_vec3(w, piece.max);
        }
    }
}

Vec3 read_vec3(ByteReader& r) {
    // One read per statement: the order of function arguments is unspecified,
    // and MSVC reads them right to left (which would swap x and z here).
    const float x = r.f32();
    const float y = r.f32();
    const float z = r.f32();
    return Vec3(x, y, z);
}

TextureRef read_texture(ByteReader& r) {
    TextureRef texture;
    texture.bank = r.i32();
    texture.record = r.i32();
    texture.opaque = r.u8() != 0;
    return texture;
}

std::vector<std::string> read_strings(ByteReader& r) {
    const int count = r.count_of_bytes();
    std::vector<std::string> list;
    list.reserve(static_cast<std::size_t>(count));
    for (int i = 0; i < count; ++i) {
        list.push_back(r.str());
    }
    return list;
}

std::vector<TextureRef> read_textures(ByteReader& r) {
    const int count = r.count_of_bytes();
    std::vector<TextureRef> list;
    list.reserve(static_cast<std::size_t>(count));
    for (int i = 0; i < count; ++i) {
        list.push_back(read_texture(r));
    }
    return list;
}

std::vector<Vertex> read_vertices(ByteReader& r) {
    const int count = r.count_of_bytes();
    const formats::ByteSpan raw =
        r.raw(static_cast<std::size_t>(count) * sizeof(Vertex));
    std::vector<Vertex> vertices(static_cast<std::size_t>(count));
    if (!raw.size) {
        return vertices;
    }
    std::memcpy(vertices.data(), raw.data, raw.size);
    return vertices;
}

std::vector<std::uint32_t> read_uints(ByteReader& r) {
    const int count = r.count_of_bytes();
    const formats::ByteSpan raw =
        r.raw(static_cast<std::size_t>(count) * sizeof(std::uint32_t));
    std::vector<std::uint32_t> values(static_cast<std::size_t>(count));
    if (!raw.size) {
        return values;
    }
    std::memcpy(values.data(), raw.data, raw.size);
    return values;
}

std::vector<BlockBucket> read_buckets(ByteReader& r) {
    const int count = r.count_of_bytes();
    std::vector<BlockBucket> buckets;
    buckets.reserve(static_cast<std::size_t>(count));
    for (int i = 0; i < count; ++i) {
        BlockBucket bucket;
        if (r.u8() != 0) {
            bucket.key.texture = read_texture(r);
        }
        bucket.key.flat = r.i32();
        bucket.vertices = read_vertices(r);
        bucket.indices = read_uints(r);
        const int pieces = r.count_of_bytes();
        bucket.pieces.reserve(static_cast<std::size_t>(pieces));
        for (int p = 0; p < pieces; ++p) {
            BlockPiece piece;
            piece.cell_x = r.i32();
            piece.cell_z = r.i32();
            piece.first = r.i32();
            piece.count = r.i32();
            piece.min = read_vec3(r);
            piece.max = read_vec3(r);
            bucket.pieces.push_back(piece);
        }
        buckets.push_back(std::move(bucket));
    }
    return buckets;
}

MapBlock::Source read_source_body(ByteReader& r) {
    MapBlock::Source source;
    source.hash = r.str();
    const int count = r.count_of_bytes();
    source.inputs.reserve(static_cast<std::size_t>(count));
    for (int i = 0; i < count; ++i) {
        BlockInput input;
        input.name = r.str();
        input.md5 = r.str();
        source.inputs.push_back(std::move(input));
    }
    source.ground_path = r.str();
    return source;
}

struct SectionRange {
    std::int64_t start = 0;
    std::int64_t end = 0;
};

struct ParsedHeader {
    int number = 0;
    bool outdoor = false;
    std::map<std::string, SectionRange> sections;
};

ParsedHeader parse_header(formats::ByteSpan bytes) {
    if (bytes.size < static_cast<std::size_t>(MapBlock::header_size) ||
        std::memcmp(bytes.data, MapBlock::magic, 4) != 0) {
        throw std::runtime_error("Not a map block.");
    }

    const std::uint16_t version = formats::read_u16(bytes, 4);
    if (version != MapBlock::format_version) {
        throw std::runtime_error(
            "Map block version " + std::to_string(version) +
            ", this build reads " + std::to_string(MapBlock::format_version) +
            ".");
    }

    ParsedHeader header;
    header.number = formats::read_i32(bytes, 8);
    header.outdoor = (formats::read_u32(bytes, 12) & 1u) != 0;
    const int count = formats::read_i32(bytes, 16);
    if (count < 0 ||
        static_cast<std::int64_t>(MapBlock::header_size) +
                static_cast<std::int64_t>(count) * MapBlock::section_entry_size >
            static_cast<std::int64_t>(bytes.size)) {
        throw std::runtime_error("Map block: the section table is cut short.");
    }

    for (int i = 0; i < count; ++i) {
        const std::size_t at =
            static_cast<std::size_t>(MapBlock::header_size) +
            static_cast<std::size_t>(i) * MapBlock::section_entry_size;
        const std::string tag(reinterpret_cast<const char*>(bytes.data + at), 4);
        const std::int64_t offset = read_i64(bytes, at + 8);
        const std::int64_t length = read_i64(bytes, at + 16);
        // Compared as size left past the offset: offset + length can overflow.
        if (offset < 0 || length < 0 ||
            offset > static_cast<std::int64_t>(bytes.size) ||
            length > static_cast<std::int64_t>(bytes.size) - offset) {
            throw std::runtime_error("Map block: section " + trim_tag(tag) +
                                     " lies outside the block.");
        }
        SectionRange range;
        range.start = offset;
        range.end = offset + length;
        header.sections[tag] = range;
    }
    return header;
}

ByteReader section_reader(formats::ByteSpan bytes,
                          const ParsedHeader& header, const char* tag) {
    const auto found = header.sections.find(tag);
    if (found == header.sections.end()) {
        throw std::runtime_error("Map block: no " + trim_tag(tag) + " section.");
    }
    return ByteReader(bytes.slice(
        static_cast<std::size_t>(found->second.start),
        static_cast<std::size_t>(found->second.end - found->second.start)));
}

}  // namespace

// ---- Writing ----

std::vector<std::uint8_t> MapBlock::to_bytes() const {
    if (!little_endian_host()) {
        throw std::runtime_error(
            "Map blocks are written on little-endian hosts only.");
    }

    std::vector<std::pair<std::string, std::vector<std::uint8_t>>> sections;
    sections.reserve(10);

    {
        ByteWriter w;
        w.str(source_hash);
        w.i32(static_cast<std::int32_t>(inputs.size()));
        for (const BlockInput& input : inputs) {
            w.str(input.name);
            w.str(input.md5);
        }
        w.str(ground_path());
        sections.emplace_back("SRC ", w.take());
    }
    {
        ByteWriter w;
        w.i32(mesh_instances);
        w.i32(enemy_count);
        w.i32(sprite_count);
        w.i32(pickup_count);
        w.i32(model_count);
        w.i32(model_count_with_robots);
        write_strings(w, missing);
        write_strings(w, missing_robots);
        sections.emplace_back("INFO", w.take());
    }
    {
        ByteWriter w;
        w.i32(terrain_cells.col);
        w.i32(terrain_cells.row);
        w.i32(terrain_cells.width);
        w.i32(terrain_cells.height);
        w.u8(ground ? 1 : 0);
        sections.emplace_back("TERR", w.take());
    }
    {
        ByteWriter w;
        const std::vector<TextureRef>* lists[] = {&model_textures,
                                                  &robot_textures,
                                                  &sprite_textures};
        for (const std::vector<TextureRef>* list : lists) {
            w.i32(static_cast<std::int32_t>(list->size()));
            for (const TextureRef& texture : *list) {
                write_texture(w, texture);
            }
        }
        sections.emplace_back("TEXR", w.take());
    }
    {
        ByteWriter w;
        write_buckets(w, world);
        sections.emplace_back("WRLD", w.take());
    }
    {
        ByteWriter w;
        write_buckets(w, robots);
        sections.emplace_back("ROBT", w.take());
    }
    {
        ByteWriter w;
        w.i32(static_cast<std::int32_t>(dynamic.size()));
        for (const BlockDynamic& d : dynamic) {
            w.i32(d.offset);
            w.i32(static_cast<std::int32_t>(d.stages.size()));
            for (const std::optional<std::vector<BlockBucket>>& stage :
                 d.stages) {
                w.u8(stage.has_value() ? 1 : 0);
                if (stage) {
                    write_buckets(w, *stage);
                }
            }
        }
        sections.emplace_back("DYNM", w.take());
    }
    {
        ByteWriter w;
        w.i32(static_cast<std::int32_t>(sprites.size()));
        for (const BlockSpriteGroup& group : sprites) {
            w.i32(group.index);
            w.i32(group.phase);
            w.i32(static_cast<std::int32_t>(group.sprites.size()));
            for (const BlockSprite& sprite : group.sprites) {
                write_vec3(w, sprite.centre);
                w.f32(sprite.size.x);
                w.f32(sprite.size.y);
                w.i32(sprite.offset);
            }
        }
        sections.emplace_back("SPRT", w.take());
    }
    {
        ByteWriter w;
        w.i32(static_cast<std::int32_t>(colliders.size()));
        for (const BlockCollider& collider : colliders) {
            w.i32(collider.offset);
            w.i32(static_cast<std::int32_t>(collider.corners.size()));
            if (!collider.corners.empty()) {
                w.raw(formats::ByteSpan(
                    reinterpret_cast<const std::uint8_t*>(
                        collider.corners.data()),
                    collider.corners.size() * sizeof(Vec3)));
            }
        }
        write_strings(w, collision_missing);
        sections.emplace_back("COLL", w.take());
    }
    {
        ByteWriter w;
        w.i32(static_cast<std::int32_t>(lamps.size()));
        for (const lights::LampLight& lamp : lamps) {
            write_vec3(w, lamp.position);
            write_vec3(w, lamp.colour);
            w.f32(lamp.range);
            w.f32(lamp.energy);
            w.u8(lamp.flicker ? 1 : 0);
            w.f32(lamp.phase);
            w.u8(lamp.lifted ? 1 : 0);
            write_vec3(w, lamp.facing);
            w.f32(lamp.coherence);
            w.str(lamp.model);
            w.i32(lamp.texture);
            w.i32(lamp.entity);
        }
        sections.emplace_back("LAMP", w.take());
    }

    ByteWriter out;
    out.magic(magic);
    out.u16(static_cast<std::uint16_t>(format_version));
    out.u16(static_cast<std::uint16_t>(header_size));
    out.i32(number);
    out.u32(outdoor ? 1u : 0u);
    out.i32(static_cast<std::int32_t>(sections.size()));
    out.zeros(12);
    std::int64_t at =
        static_cast<std::int64_t>(header_size) +
        static_cast<std::int64_t>(sections.size()) * section_entry_size;
    for (const std::pair<std::string, std::vector<std::uint8_t>>& section :
         sections) {
        write_tag(out, section.first);
        out.u32(0);
        out.i64(at);
        out.i64(static_cast<std::int64_t>(section.second.size()));
        at += static_cast<std::int64_t>(section.second.size());
    }
    for (const std::pair<std::string, std::vector<std::uint8_t>>& section :
         sections) {
        out.raw(section.second);
    }
    return out.take();
}

// ---- Reading ----

MapBlock MapBlock::read(formats::ByteSpan bytes, const GroundSource& grounds) {
    const ParsedHeader header = parse_header(bytes);

    try {
        MapBlock block;
        block.number = header.number;
        block.outdoor = header.outdoor;

        std::string ground_path;
        {
            ByteReader r = section_reader(bytes, header, "SRC ");
            const Source source = read_source_body(r);
            block.source_hash = source.hash;
            block.inputs = source.inputs;
            ground_path = source.ground_path;
        }

        {
            ByteReader r = section_reader(bytes, header, "INFO");
            block.mesh_instances = r.i32();
            block.enemy_count = r.i32();
            block.sprite_count = r.i32();
            block.pickup_count = r.i32();
            block.model_count = r.i32();
            block.model_count_with_robots = r.i32();
            block.missing = read_strings(r);
            block.missing_robots = read_strings(r);
        }

        {
            ByteReader r = section_reader(bytes, header, "TERR");
            block.terrain_cells.col = r.i32();
            block.terrain_cells.row = r.i32();
            block.terrain_cells.width = r.i32();
            block.terrain_cells.height = r.i32();
            if (r.u8() != 0) {
                if (!grounds) {
                    throw std::runtime_error("Map block: its ground " +
                                             ground_path + " is missing.");
                }
                std::optional<std::vector<std::uint8_t>> ground_bytes =
                    grounds(ground_path);
                if (!ground_bytes) {
                    throw std::runtime_error("Map block: its ground " +
                                             ground_path + " is missing.");
                }
                MapGround layer = MapGround::read(*ground_bytes);
                if (layer.path() != ground_path) {
                    throw std::runtime_error("Map block: " + ground_path +
                                             " holds the ground " + layer.key() +
                                             ".");
                }
                block.terrain = layer.crop(block.terrain_cells);
                block.ground = std::move(layer);
            }
        }

        {
            ByteReader r = section_reader(bytes, header, "TEXR");
            block.model_textures = read_textures(r);
            block.robot_textures = read_textures(r);
            block.sprite_textures = read_textures(r);
        }

        {
            ByteReader r = section_reader(bytes, header, "DYNM");
            const int count = r.count_of_bytes();
            block.dynamic.reserve(static_cast<std::size_t>(count));
            for (int d = 0; d < count; ++d) {
                BlockDynamic mesh;
                mesh.offset = r.i32();
                const int stages = r.count_of_bytes();
                mesh.stages.reserve(static_cast<std::size_t>(stages));
                for (int s = 0; s < stages; ++s) {
                    if (r.u8() != 0) {
                        mesh.stages.push_back(read_buckets(r));
                    } else {
                        mesh.stages.push_back(std::nullopt);
                    }
                }
                block.dynamic.push_back(std::move(mesh));
            }
        }

        {
            ByteReader r = section_reader(bytes, header, "SPRT");
            const int count = r.count_of_bytes();
            block.sprites.reserve(static_cast<std::size_t>(count));
            for (int g = 0; g < count; ++g) {
                BlockSpriteGroup group;
                group.index = r.i32();
                group.phase = r.i32();
                const int sprites = r.count_of_bytes();
                group.sprites.reserve(static_cast<std::size_t>(sprites));
                for (int k = 0; k < sprites; ++k) {
                    BlockSprite sprite;
                    sprite.centre = read_vec3(r);
                    sprite.size.x = r.f32();
                    sprite.size.y = r.f32();
                    sprite.offset = r.i32();
                    group.sprites.push_back(sprite);
                }
                block.sprites.push_back(std::move(group));
            }
        }

        {
            ByteReader r = section_reader(bytes, header, "COLL");
            const int count = r.count_of_bytes();
            block.colliders.reserve(static_cast<std::size_t>(count));
            for (int c = 0; c < count; ++c) {
                BlockCollider collider;
                collider.offset = r.i32();
                const int corners = r.count_of_bytes();
                const formats::ByteSpan raw =
                    r.raw(static_cast<std::size_t>(corners) * sizeof(Vec3));
                collider.corners.resize(static_cast<std::size_t>(corners));
                if (raw.size) {
                    std::memcpy(collider.corners.data(), raw.data, raw.size);
                }
                block.colliders.push_back(std::move(collider));
            }
            block.collision_missing = read_strings(r);
        }

        {
            ByteReader r = section_reader(bytes, header, "LAMP");
            const int count = r.count_of_bytes();
            block.lamps.reserve(static_cast<std::size_t>(count));
            for (int k = 0; k < count; ++k) {
                lights::LampLight lamp;
                lamp.position = read_vec3(r);
                lamp.colour = read_vec3(r);
                lamp.range = r.f32();
                lamp.energy = r.f32();
                lamp.flicker = r.u8() != 0;
                lamp.phase = r.f32();
                lamp.lifted = r.u8() != 0;
                lamp.facing = read_vec3(r);
                lamp.coherence = r.f32();
                lamp.model = r.str();
                lamp.texture = r.i32();
                lamp.entity = r.i32();
                block.lamps.push_back(std::move(lamp));
            }
        }

        {
            ByteReader r = section_reader(bytes, header, "WRLD");
            block.world = read_buckets(r);
        }
        {
            ByteReader r = section_reader(bytes, header, "ROBT");
            block.robots = read_buckets(r);
        }
        return block;
    } catch (const CutShort&) {
        throw std::runtime_error("Map block: a section is cut short.");
    } catch (const BadCount&) {
        throw std::runtime_error("Map block: a bad count.");
    }
}

MapBlock::Source MapBlock::read_source(formats::ByteSpan bytes) {
    if (bytes.size < static_cast<std::size_t>(header_size)) {
        throw std::runtime_error("Map block: the source section is cut short.");
    }

    const int count = formats::read_i32(bytes, 16);
    if (std::memcmp(bytes.data, magic, 4) != 0 ||
        formats::read_u16(bytes, 4) != format_version || count < 1 ||
        count > 256) {
        throw std::runtime_error("Not a map block of this version.");
    }

    const std::size_t table =
        static_cast<std::size_t>(count) * section_entry_size;
    const std::size_t body_at =
        static_cast<std::size_t>(header_size) + table;
    if (body_at > bytes.size) {
        throw std::runtime_error("Map block: the source section is cut short.");
    }

    const std::size_t at = static_cast<std::size_t>(header_size);
    const std::string first(reinterpret_cast<const char*>(bytes.data + at), 4);
    if (first != "SRC ") {
        throw std::runtime_error(
            "Map block: the source section is not first.");
    }

    const std::int64_t length = read_i64(bytes, at + 16);
    if (length < 0 ||
        static_cast<std::uint64_t>(length) > bytes.size - body_at) {
        throw std::runtime_error("Map block: the source section is cut short.");
    }

    try {
        ByteReader r(bytes.slice(body_at, static_cast<std::size_t>(length)));
        return read_source_body(r);
    } catch (const CutShort&) {
        throw std::runtime_error("Map block: the source section is cut short.");
    } catch (const BadCount&) {
        throw std::runtime_error("Map block: a bad count.");
    }
}

}  // namespace skynet::baking
