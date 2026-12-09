// Port of SkyNet.Game/Navigation/NavMesh.cs: baking a map's walkable polygons
// for one agent, the source hash that makes a cached mesh stale, and the mesh's
// own file (see nav_mesh.h).
//
// One difference from the C# port's file: its Detour mesh goes out in DotRecast's
// "mesh set" format (DtMeshSetWriter). The C++ Detour has no such writer, so the
// port writes the tiles as Detour hands them back — each tile's own
// dtCreateNavMeshData blob with its box — and adding them again rebuilds the
// same mesh. The header before them is the C# one (agent, cells, area, spots,
// source hash), and both ends of the port read the same bytes.

#include "world/navigation/nav_mesh.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <limits>
#include <utility>

#include "DetourNavMesh.h"
#include "retroeng/core/file_io.h"
#include "retroeng/core/log.h"
#include "world/navigation/nav_joins.h"
#include "world/navigation/nav_recast.h"

namespace skynet::navigation {

namespace {

using retroeng::physics::Triangle;
using retroeng::Vec3;

constexpr std::uint64_t hash_start = 14695981039346656037ULL;
/// The drop links are kept by their start's cell this wide.
constexpr float drop_cell = 64.0f;

std::pair<int, int> cell_of(const Vec3& p) {
    return {static_cast<int>(std::floor(p.x / drop_cell)),
            static_cast<int>(std::floor(p.z / drop_cell))};
}
constexpr std::uint64_t hash_prime = 1099511628211ULL;

std::uint64_t mix(std::uint64_t h, const Vec3& v) {
    const auto bits = [](float value) {
        std::uint32_t out = 0;
        std::memcpy(&out, &value, sizeof(out));
        return out;
    };
    h = (h ^ bits(v.x)) * hash_prime;
    h = (h ^ bits(v.y)) * hash_prime;
    return (h ^ bits(v.z)) * hash_prime;
}

std::uint64_t hash_of(const std::vector<Triangle>& triangles) {
    std::uint64_t h = hash_start;
    for (const Triangle& t : triangles) {
        h = mix(h, t.a);
        h = mix(h, t.b);
        h = mix(h, t.c);
    }
    return h;
}

/// Every triangle of the world and the box they fill.
std::vector<Triangle> world_triangles(
    const retroeng::physics::CollisionWorld& world,
    retroeng::physics::Box& box) {
    box = retroeng::physics::Box::empty();
    for (const retroeng::physics::TriangleSource* source : world.sources()) {
        if (source == nullptr) {
            continue;
        }
        const retroeng::physics::Box bounds = source->bounds();
        box.min = retroeng::min(box.min, bounds.min);
        box.max = retroeng::max(box.max, bounds.max);
    }

    std::vector<Triangle> triangles;
    if (!box.is_empty()) {
        world.gather(box, triangles);
    }
    return triangles;
}

/// Bytes out, little endian.
struct Writer {
    std::vector<std::uint8_t> bytes;

    void u32(std::uint32_t value) {
        for (int i = 0; i < 4; ++i) {
            bytes.push_back(
                static_cast<std::uint8_t>((value >> (i * 8)) & 0xFFu));
        }
    }
    void i32(std::int32_t value) { u32(static_cast<std::uint32_t>(value)); }
    void u64(std::uint64_t value) {
        for (int i = 0; i < 8; ++i) {
            bytes.push_back(
                static_cast<std::uint8_t>((value >> (i * 8)) & 0xFFu));
        }
    }
    void f32(float value) {
        std::uint32_t bits = 0;
        std::memcpy(&bits, &value, sizeof(bits));
        u32(bits);
    }
    void u8(std::uint8_t value) { bytes.push_back(value); }
    void raw(const void* data, std::size_t size) {
        const auto* first = static_cast<const std::uint8_t*>(data);
        bytes.insert(bytes.end(), first, first + size);
    }
};

/// Bytes in, little endian; a read past the end throws.
struct Reader {
    const std::uint8_t* data = nullptr;
    std::size_t size = 0;
    std::size_t at = 0;

    bool done() const { return at >= size; }
    void need(std::size_t count) const {
        if (at + count > size) {
            throw std::runtime_error("nav file ends before its data");
        }
    }
    std::uint32_t u32() {
        need(4);
        std::uint32_t value = 0;
        for (int i = 0; i < 4; ++i) {
            value |= static_cast<std::uint32_t>(data[at + static_cast<std::size_t>(i)])
                     << (i * 8);
        }
        at += 4;
        return value;
    }
    std::int32_t i32() { return static_cast<std::int32_t>(u32()); }
    std::uint64_t u64() {
        need(8);
        std::uint64_t value = 0;
        for (int i = 0; i < 8; ++i) {
            value |= static_cast<std::uint64_t>(data[at + static_cast<std::size_t>(i)])
                     << (i * 8);
        }
        at += 8;
        return value;
    }
    float f32() {
        const std::uint32_t bits = u32();
        float value = 0.0f;
        std::memcpy(&value, &bits, sizeof(value));
        return value;
    }
    std::uint8_t u8() {
        need(1);
        return data[at++];
    }
};

/// An area corner: a presence byte, then x and z.
void write_area(Writer& writer, const std::optional<Vec2>& corner) {
    writer.u8(corner ? 1 : 0);
    if (!corner) {
        return;
    }
    writer.f32(corner->x);
    writer.f32(corner->y);
}

std::optional<Vec2> read_area(Reader& reader) {
    if (reader.u8() == 0) {
        return std::nullopt;
    }
    return Vec2{reader.f32(), reader.f32()};
}

}  // namespace

NavMesh::NavMesh(std::shared_ptr<NavDetourMesh> detour, NavAgent agent,
                 NavBuild settings, std::uint64_t source)
    : detour_(std::move(detour)),
      agent_(agent),
      settings_(std::move(settings)),
      source_(source) {
    for (const Link& link : drops()) {
        drops_by_cell_[cell_of(link.first)].push_back(link);
    }
}

std::vector<NavMesh::Link> NavMesh::drops() const {
    std::vector<Link> out;
    if (!detour_ || detour_->mesh == nullptr) {
        return out;
    }

    const dtNavMesh& nav = *detour_->mesh;
    for (int i = 0; i < nav.getMaxTiles(); ++i) {
        const dtMeshTile* tile = nav.getTile(i);
        if (tile == nullptr || tile->header == nullptr) {
            continue;
        }

        for (int c = 0; c < tile->header->offMeshConCount; ++c) {
            const float* pos = tile->offMeshCons[c].pos;
            const Vec3 from{pos[0], pos[1], pos[2]};
            const Vec3 to{pos[3], pos[4], pos[5]};
            if (from == to) {
                continue;  // a spare (link slots for a neighbour's landing)
            }
            out.emplace_back(from, to);
        }
    }
    return out;
}

bool NavMesh::is_link(const Vec3& from, const Vec3& to, float slack) const {
    const auto [cx, cz] = cell_of(from);
    for (int x = cx - 1; x <= cx + 1; x++) {
        for (int z = cz - 1; z <= cz + 1; z++) {
            const auto found = drops_by_cell_.find({x, z});
            if (found == drops_by_cell_.end()) {
                continue;
            }

            for (const Link& link : found->second) {
                if ((link.first - from).length() <= slack &&
                    (link.second - to).length() <= slack) {
                    return true;
                }
            }
        }
    }
    return false;
}

NavMesh::~NavMesh() = default;

std::shared_ptr<NavMesh> NavMesh::build(
    const retroeng::physics::CollisionWorld& world, const NavAgent& agent,
    const NavBuild& settings) {
    retroeng::physics::Box box;
    const std::vector<Triangle> triangles = world_triangles(world, box);
    const std::uint64_t source = hash_of(triangles);
    if (box.is_empty()) {
        return nullptr;
    }

    // The settings' area, cut from the world's box.
    if (settings.area_min && settings.area_max) {
        const Vec3 min{std::max(box.min.x, settings.area_min->x), box.min.y,
                       std::max(box.min.z, settings.area_min->y)};
        const Vec3 max{std::min(box.max.x, settings.area_max->x), box.max.y,
                       std::min(box.max.z, settings.area_max->y)};
        box.min = min;
        box.max = retroeng::max(min, max);
    }

    // The soup, each triangle's corners in order, turned up (Recast walks only
    // faces whose normal points up) and degenerate ones left out.
    //
    // The bake's box gets headroom: Recast's heightfield holds spans between
    // bmin.y and bmax.y, so a flat map (every triangle at one height, the test's
    // floor) would offer it no room at all.
    box.min.y -= settings.cell_height * 2.0f;
    box.max.y += std::max(agent.height, settings.cell_height * 2.0f);
    std::vector<float> verts;
    std::vector<int> faces;
    verts.reserve(triangles.size() * 9);
    faces.reserve(triangles.size() * 3);
    for (const Triangle& t : triangles) {
        if (t.cross().length_squared() < 1e-6f) {
            continue;
        }
        // Upturned: Recast walks only faces whose normal points up.
        const Vec3& b = t.cross().y < 0.0f ? t.c : t.b;
        const Vec3& c = t.cross().y < 0.0f ? t.b : t.c;
        const Vec3 corners[3] = {t.a, b, c};
        for (const Vec3& corner : corners) {
            verts.push_back(corner.x);
            verts.push_back(corner.y);
            verts.push_back(corner.z);
        }
        const int first = static_cast<int>(faces.size());
        faces.push_back(first);
        faces.push_back(first + 1);
        faces.push_back(first + 2);
    }

    std::shared_ptr<NavDetourMesh> detour =
        recast::bake(verts, faces, box.min, box.max, agent, settings, world);
    if (!detour || detour->mesh == nullptr) {
        return nullptr;
    }

    return std::make_shared<NavMesh>(std::move(detour), agent, settings, source);
}

std::uint64_t NavMesh::hash(const retroeng::physics::CollisionWorld& world) {
    retroeng::physics::Box box;
    return hash_of(world_triangles(world, box));
}

bool NavMesh::is_for(const retroeng::physics::CollisionWorld& world,
                     const NavAgent& agent, const NavBuild& settings) const {
    return agent_ == agent && settings_ == settings && source_ == hash(world);
}

bool NavMesh::save(const std::string& path) const {
    if (!detour_ || detour_->mesh == nullptr) {
        return false;
    }

    Writer writer;
    writer.u32(magic);
    writer.u32(version);
    writer.f32(agent_.radius);
    writer.f32(agent_.height);
    writer.f32(agent_.step_height);
    writer.f32(agent_.max_slope_degrees);
    writer.f32(agent_.max_drop);
    writer.f32(settings_.cell_size);
    writer.f32(settings_.cell_height);
    write_area(writer, settings_.area_min);
    write_area(writer, settings_.area_max);
    // The spots: a count (-1: none), x and z each, then the reach.
    writer.i32(settings_.spots_set
                   ? static_cast<std::int32_t>(settings_.spots.size())
                   : -1);
    for (const Vec2& spot : settings_.spots) {
        writer.f32(spot.x);
        writer.f32(spot.y);
    }
    writer.f32(settings_.reach);
    writer.u64(source_);

    const dtNavMesh* nav = detour_->mesh;
    writer.u32(static_cast<std::uint32_t>(nav->getMaxTiles()));
    for (int i = 0; i < nav->getMaxTiles(); ++i) {
        const dtMeshTile* tile = nav->getTile(i);
        if (tile == nullptr || tile->header == nullptr || tile->data == nullptr) {
            writer.u32(0);
            continue;
        }
        writer.u32(1);
        writer.i32(tile->header->x);
        writer.i32(tile->header->y);
        for (int axis = 0; axis < 3; ++axis) {
            writer.f32(tile->header->bmin[axis]);
        }
        for (int axis = 0; axis < 3; ++axis) {
            writer.f32(tile->header->bmax[axis]);
        }
        writer.u32(static_cast<std::uint32_t>(tile->dataSize));
        writer.raw(tile->data, static_cast<std::size_t>(tile->dataSize));
    }

    try {
        retroeng::FileWriter file(path);
        file.write(writer.bytes.data(), writer.bytes.size());
        file.close();
    } catch (const std::exception& e) {
        retroeng::Log::warn("Nav", path + " not saved (" + e.what() + ")");
        return false;
    }
    return true;
}

std::shared_ptr<NavMesh> NavMesh::load(const std::string& path) {
    std::shared_ptr<retroeng::FileHandle> handle =
        retroeng::FileHandle::open_read(path);
    if (!handle || handle->size() < 8) {
        return nullptr;
    }

    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(handle->size()));
    handle->read_at(0, bytes.data(), bytes.size());

    try {
        Reader reader{bytes.data(), bytes.size(), 0};
        if (reader.u32() != magic || reader.u32() != version) {
            return nullptr;
        }

        NavAgent agent;
        agent.radius = reader.f32();
        agent.height = reader.f32();
        agent.step_height = reader.f32();
        agent.max_slope_degrees = reader.f32();
        agent.max_drop = reader.f32();

        NavBuild settings;
        settings.cell_size = reader.f32();
        settings.cell_height = reader.f32();
        settings.area_min = read_area(reader);
        settings.area_max = read_area(reader);
        const std::int32_t spots = reader.i32();
        settings.spots_set = spots >= 0;
        for (std::int32_t i = 0; i < spots; ++i) {
            settings.spots.push_back(Vec2{reader.f32(), reader.f32()});
        }
        settings.reach = reader.f32();
        const std::uint64_t source = reader.u64();

        auto nav = std::make_shared<NavDetourMesh>();
        nav->mesh = dtAllocNavMesh();
        if (nav->mesh == nullptr) {
            return nullptr;
        }

        dtNavMeshParams params{};
        const std::uint32_t tiles = reader.u32();
        // The tiles' boxes give the mesh's own origin back (its first tile's
        // bmin is the world's, its spacing the tile width): the first tile with
        // data names it.
        const std::size_t tiles_start = reader.at;
        bool origin_known = false;
        for (std::uint32_t i = 0; i < tiles; ++i) {
            if (reader.u32() == 0) {
                continue;
            }
            const int x = reader.i32();
            const int y = reader.i32();
            float bmin[3] = {0.0f, 0.0f, 0.0f};
            float bmax[3] = {0.0f, 0.0f, 0.0f};
            for (int axis = 0; axis < 3; ++axis) {
                bmin[axis] = reader.f32();
            }
            for (int axis = 0; axis < 3; ++axis) {
                bmax[axis] = reader.f32();
            }
            const std::uint32_t size = reader.u32();
            reader.need(size);
            reader.at += size;

            if (!origin_known) {
                const float tile_width = bmax[0] - bmin[0];
                params.orig[0] = bmin[0] - static_cast<float>(x) * tile_width;
                params.orig[1] = bmin[1];
                params.orig[2] = bmin[2] - static_cast<float>(y) * tile_width;
                params.tileWidth = tile_width;
                params.tileHeight = bmax[2] - bmin[2];
                origin_known = true;
            }
        }
        params.maxTiles = std::max(1, static_cast<int>(tiles));
        params.maxPolys = recast::max_polys_per_tile(static_cast<int>(tiles));
        if (!origin_known || dtStatusFailed(nav->mesh->init(&params))) {
            return nullptr;
        }

        reader.at = tiles_start;
        for (std::uint32_t i = 0; i < tiles; ++i) {
            if (reader.u32() == 0) {
                continue;
            }
            (void)reader.i32();
            (void)reader.i32();
            for (int axis = 0; axis < 6; ++axis) {
                (void)reader.f32();
            }
            const std::uint32_t size = reader.u32();
            reader.need(size);

            auto* data = static_cast<unsigned char*>(dtAlloc(
                size, DT_ALLOC_PERM));
            if (data == nullptr) {
                return nullptr;
            }
            std::memcpy(data, bytes.data() + reader.at, size);
            reader.at += size;
            if (dtStatusFailed(nav->mesh->addTile(data, static_cast<int>(size),
                                                  DT_TILE_FREE_DATA, 0,
                                                  nullptr))) {
                dtFree(data);
            }
        }
        nav_joins::cut(*nav->mesh, agent.step_height);  // the tiles link again

        return std::make_shared<NavMesh>(std::move(nav), agent, settings,
                                         source);
    } catch (const std::exception& e) {
        retroeng::Log::warn("Nav", path + ": " + e.what());
        return nullptr;
    }
}

std::vector<std::vector<Vec3>> NavMesh::outlines() const {
    std::vector<std::vector<Vec3>> result;
    if (!detour_ || detour_->mesh == nullptr) {
        return result;
    }

    const dtNavMesh& nav = *detour_->mesh;
    for (int i = 0; i < nav.getMaxTiles(); ++i) {
        const dtMeshTile* tile = nav.getTile(i);
        if (tile == nullptr || tile->header == nullptr) {
            continue;
        }

        for (int p = 0; p < tile->header->polyCount; ++p) {
            const dtPoly& poly = tile->polys[p];
            std::vector<Vec3> corners;
            corners.reserve(static_cast<std::size_t>(poly.vertCount));
            for (int k = 0; k < poly.vertCount; ++k) {
                const int v = static_cast<int>(poly.verts[k]) * 3;
                corners.emplace_back(tile->verts[v], tile->verts[v + 1],
                                     tile->verts[v + 2]);
            }
            result.push_back(std::move(corners));
        }
    }
    return result;
}

}  // namespace skynet::navigation
