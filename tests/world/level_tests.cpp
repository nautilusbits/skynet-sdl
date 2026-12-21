#include "support/test_support.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <memory>
#include <optional>
#include <random>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "support/bytes_builder.h"
#include "retroeng/core/file_io.h"
#include "retroeng/core/math.h"
#include "retroeng/render/handles.h"
#include "retroeng/render/material.h"
#include "retroeng/render/shading.h"
#include "retroeng/render/surface.h"
#include "retroeng/render/vertex.h"
#include "formats/game_data.h"
#include "formats/map_file.h"
#include "formats/model3d.h"
#include "formats/palette.h"
#include "formats/texture_bank.h"
#include "world/baking/map_baker.h"
#include "world/baking/map_block.h"
#include "render/level.h"
#include "assets/model_mesh.h"
#include "assets/static_batch.h"
#include "world/terrain.h"
#include "assets/texture_store.h"
#include "world/dusk_maps.h"

namespace skynet_tests {

using retroeng::Mat4;
using retroeng::Vec2;
using retroeng::Vec3;
using retroeng::Vec4;
using retroeng::render::RenderState;
using retroeng::render::Shading;
using retroeng::render::TextureHandle;
using retroeng::render::Vertex;
using skynet::formats::ByteSpan;
using skynet::formats::GameData;
using skynet::formats::HazeTable;
using skynet::formats::MapFile;
using skynet::formats::Model3D;
using skynet::formats::Palette;
using skynet::formats::TextureBank;
using skynet::AtlasLayout;
using skynet::baking::BlockBucket;
using skynet::baking::BlockKey;
using skynet::baking::MapBaker;
using skynet::Level;
using skynet::GpuTexture;
using skynet::ModelMesh;
using skynet::ModelSurface;
using skynet::StaticBatch;
using skynet::SurfaceKey;
using skynet::Terrain;
using skynet::TerrainCells;
using skynet::TerrainGeometry;
using skynet::TextureRef;
using skynet::TextureStore;

namespace {

/// A throw-away folder under the system temp directory, removed when the test
/// ends.
class TempDir {
public:
    TempDir() {
        static std::atomic<int> counter{0};
        const std::string base =
            std::filesystem::temp_directory_path().u8string();
        char suffix[128];
        std::snprintf(suffix, sizeof(suffix), "skynet-level-tests-%d-%d",
                      static_cast<int>(std::random_device{}() & 0x7fffffff),
                      counter.fetch_add(1));
        path_ = retroeng::path_join(base, suffix);
        retroeng::create_directories(path_);
    }

    ~TempDir() {
        std::error_code error;
        std::filesystem::remove_all(std::filesystem::u8path(path_), error);
    }

    TempDir(const TempDir&) = delete;
    TempDir& operator=(const TempDir&) = delete;

    const std::string& path() const { return path_; }

private:
    std::string path_;
};

void write_file(const std::string& dir, std::string_view name,
                const Bytes& bytes) {
    retroeng::FileWriter writer(retroeng::path_join(dir, std::string(name)));
    if (bytes.size() > 0) {
        writer.write(bytes.data().data(), bytes.size());
    }
    writer.close();
}

/// A TEXTURE.NNN of `count` flat-colour records; record `i` holds palette
/// index `70 + i`.
Bytes flat_bank(int count) {
    Bytes bytes;
    bytes.u16(count);
    std::string name = "flat";
    name.resize(16, ' ');
    bytes.ascii(name).pad_to(26);
    for (int i = 0; i < count; ++i) {
        bytes.u8(0).u8(70 + i).u32(0).zeros(14);
    }
    return bytes;
}

/// A record descriptor of the texture bank format (28 bytes).
void descriptor(Bytes& bytes, int width, int height, std::uint32_t pixel_rel,
                int row_gap, int depth, int ms = 0) {
    bytes.u32(0).u16(width).u16(height).u16(0).zeros(4).u32(pixel_rel).u16(
        row_gap).u16(depth).u16(ms).zeros(4);
}

/// TEXTURE.010: a 2 x 2 wall, a flat colour 9, and a two-frame 2 x 2 sprite
/// (the second frame 1 x 1, so the store centres it in the larger frame).
Bytes levels_bank() {
    constexpr int desc_wall = 86;    // 26 + 3 * 20
    constexpr int desc_sprite = 120; // after the wall's pixels
    Bytes bytes;
    bytes.u16(3);
    std::string name = "levels";
    name.resize(16, ' ');
    bytes.ascii(name).pad_to(26);
    bytes.u8(0).u8(0).u32(desc_wall).zeros(14);
    bytes.u8(0).u8(9).u32(0).zeros(14);
    bytes.u8(0).u8(0).u32(desc_sprite).zeros(14);

    // Wall: 2 x 2 at stride 3 (row gap 1).
    descriptor(bytes, 2, 2, 28, 1, 1);
    bytes.u8(1).u8(2).u8(3).u8(4).u8(5);
    bytes.u8(0).pad_to(desc_sprite);

    // Sprite: frame table at +28; frame 0 at +8, frame 1 at +20.
    descriptor(bytes, 2, 2, 28, 0, 2, 50);
    bytes.u32(8).u32(20);
    bytes.u16(2).u16(2).u8(0).u8(0).u8(5).u8(6).u8(0).u8(0).u8(7).u8(8);
    bytes.u16(1).u16(1).u8(0).u8(0).u8(9);
    return bytes;
}

/// TEXTURE.302: an 8 x 4 wall, a 128 x 1 wall and a flat colour, so the atlas
/// slot is the largest tile size (128) and the sizes beyond the bank's records
/// are 1 x 1.
Bytes tiles_bank() {
    constexpr int desc_a = 86;
    constexpr int desc_b = 149; // after A's row-gap pixels
    Bytes bytes;
    bytes.u16(3);
    std::string name = "tiles";
    name.resize(16, ' ');
    bytes.ascii(name).pad_to(26);
    bytes.u8(0).u8(0).u32(desc_a).zeros(14);
    bytes.u8(0).u8(0).u32(desc_b).zeros(14);
    bytes.u8(0).u8(0).u32(0).zeros(14);

    descriptor(bytes, 8, 4, 28, 1, 1);
    for (int i = 0; i < 35; ++i) {
        bytes.u8(i);
    }

    descriptor(bytes, 128, 1, 28, 1, 1);
    for (int i = 0; i < 128; ++i) {
        bytes.u8(i);
    }
    return bytes;
}

/// A 768-byte palette of 6-bit values (all 32, so index 0x11 is 130).
Bytes game_palette() {
    Bytes bytes;
    for (int i = 0; i < Palette::raw_size; ++i) {
        bytes.u8(32);
    }
    return bytes;
}

/// HAZE.000: 64 rows of 256 bytes, every index to 0.
Bytes haze_table() {
    Bytes bytes;
    for (int i = 0; i < HazeTable::size; ++i) {
        bytes.u8(0);
    }
    return bytes;
}

/// A data folder with the two probes and the banks the world modules read.
class Folder {
public:
    Folder() {
        write_file(dir_.path(), "MDMDMAP2.BSA", Bytes{});
        write_file(dir_.path(), "SKYNET.COL", game_palette());
        write_file(dir_.path(), "HAZE.000", haze_table());
        write_file(dir_.path(), "TEXTURE.000", flat_bank(8));
        write_file(dir_.path(), "TEXTURE.010", levels_bank());
        write_file(dir_.path(), "TEXTURE.011", levels_bank());
        write_file(dir_.path(), "TEXTURE.302", tiles_bank());
        data_ = GameData::open(dir_.path());
        CHECK(data_ != nullptr);
    }

    const std::string& path() const { return dir_.path(); }
    GameData& data() { return *data_; }
    const GameData& data() const { return *data_; }

private:
    TempDir dir_;
    std::unique_ptr<GameData> data_;
};

bool near(float expected, float actual) {
    return std::fabs(expected - actual) < 1e-4f;
}

void near_vec(const Vec3& expected, const Vec3& actual) {
    CHECK(near(expected.x, actual.x));
    CHECK(near(expected.y, actual.y));
    CHECK(near(expected.z, actual.z));
}

void near_uv(const Vec2& expected, const Vec2& actual) {
    CHECK(near(expected.x, actual.x));
    CHECK(near(expected.y, actual.y));
}

// ---- Model files -------------------------------------------------------------

Bytes model_header(const char* version, int verts, int faces,
                   std::uint32_t v30, std::uint32_t n34,
                   std::uint32_t f3c) {
    Bytes bytes;
    bytes.ascii(version)
        .u32(static_cast<std::uint32_t>(verts))
        .u32(static_cast<std::uint32_t>(faces))
        .u32(0)
        .u32(0)
        .u32(0)
        .zeros(0x30 - 0x18)
        .u32(v30)
        .u32(n34)
        .u32(0)
        .u32(f3c);
    return bytes;
}

void model_vert(Bytes& bytes, int x, int y, int z) {
    bytes.u32(static_cast<std::uint32_t>(x))
        .u32(static_cast<std::uint32_t>(y))
        .u32(static_cast<std::uint32_t>(z));
}

void model_face(Bytes& bytes, int texture,
                std::array<int, 3> corners = {0, 1, 2}) {
    bytes.u8(3).u8(0).u16(texture).u32(0);
    for (const int corner : corners) {
        bytes.u32(static_cast<std::uint32_t>(corner * 12)).u16(0).u16(0);
    }
}

/// Four triangles over four vertices, each with one of the texture words the
/// world modules care about: a flat colour, bank 1 (missing), a real record
/// of bank 10 and its animated record.
Bytes words_model() {
    constexpr int vertex_offset = 0x40;
    constexpr int faces_offset = vertex_offset + 4 * 12;
    constexpr int faces_end = faces_offset + 4 * 32;
    Bytes bytes =
        model_header("v2.7", 4, 4, vertex_offset, faces_end, faces_offset);
    model_vert(bytes, 0, 0, 0);
    model_vert(bytes, 256, 0, 0);
    model_vert(bytes, 0, 0, 256);
    model_vert(bytes, 0, 256, 0);
    model_face(bytes, 7, {0, 1, 3});     // flat colour 7 (bank 0)
    model_face(bytes, 0x80, {0, 3, 2});  // bank 1, record 0 (no TEXTURE.001)
    model_face(bytes, 1280);             // bank 10, record 0
    model_face(bytes, 1282, {1, 3, 2});  // bank 10, record 2 (animated)
    CHECK_EQ(static_cast<std::size_t>(faces_end), bytes.size());
    return bytes;
}

ModelSurface triangle_surface(TextureHandle texture, int flat_index,
                              const Vec3& normal) {
    ModelSurface surface;
    surface.key = SurfaceKey{texture, flat_index};
    surface.vertices = {
        Vertex{Vec3{0, 0, 0}, Vec2{0, 0}, Vertex::white,
               Vertex::pack_normal(normal)},
        Vertex{Vec3{1, 0, 0}, Vec2{1, 0}, Vertex::white,
               Vertex::pack_normal(normal)},
        Vertex{Vec3{0, 1, 0}, Vec2{0, 1}, Vertex::white,
               Vertex::pack_normal(normal)},
    };
    surface.normals.assign(3, normal);
    surface.indices = {0, 1, 2};
    return surface;
}

/// BLG2.3D's flaw (#96): a textured face, a flat-colour copy of it over the
/// same corners from another start, and a copy facing the other way.
Bytes duplicate_model() {
    constexpr int vertex_offset = 0x40;
    constexpr int faces_offset = vertex_offset + 3 * 12;
    constexpr int faces_end = faces_offset + 3 * 32;
    Bytes bytes =
        model_header("v2.7", 3, 3, vertex_offset, faces_end, faces_offset);
    model_vert(bytes, 0, 0, 0);
    model_vert(bytes, 256, 0, 0);
    model_vert(bytes, 0, 0, 256);
    model_face(bytes, 1280);
    model_face(bytes, 7, {1, 2, 0});
    model_face(bytes, 7, {2, 1, 0});
    CHECK_EQ(static_cast<std::size_t>(faces_end), bytes.size());
    return bytes;
}

// ---- TextureStore ------------------------------------------------------------

void texture_store_tests() {
    const Folder folder;
    TextureStore store(nullptr, folder.data());

    const TextureBank* bank = store.bank(10);
    CHECK(bank != nullptr);
    if (bank != nullptr) {
        CHECK_EQ(3u, bank->records().size());
    }

    // The wall record: 2 x 2 at stride 3, so the row gap is skipped.
    const skynet::formats::TextureRecord* wall = store.record(10, 0);
    CHECK(wall != nullptr);
    if (wall != nullptr) {
        CHECK_EQ(2, wall->width);
        CHECK_EQ(2, wall->height);
        CHECK(wall->pixels == std::vector<std::uint8_t>({1, 2, 4, 5}));
    }

    // The flat colour record, and the index clamping.
    const skynet::formats::TextureRecord* flat = store.record(10, 1);
    CHECK(flat != nullptr);
    if (flat != nullptr) {
        CHECK_EQ(1, flat->width);
        CHECK_EQ(1, flat->height);
        CHECK_EQ(9, flat->pixels[0]);
    }
    CHECK(store.record(10, 99) == store.record(10, 2));
    CHECK_EQ(wall, store.record(10, -3));

    // A bank that is not in the folder.
    CHECK(store.bank(12) == nullptr);
    CHECK(store.record(12, 0) == nullptr);

    // The stand-in handles are the creation order, one per (record, opacity).
    const std::optional<GpuTexture> wall_texture = store.get(10, 0, false);
    CHECK(wall_texture.has_value());
    if (wall_texture) {
        CHECK_EQ(2, wall_texture->width);
        CHECK_EQ(2, wall_texture->height);
        CHECK_EQ(1, wall_texture->frames);
        CHECK_EQ(0, wall_texture->ms_per_frame);
        CHECK(!wall_texture->animated());
        CHECK_EQ(TextureHandle({1, 1}), wall_texture->handle);
    }
    CHECK_EQ(1u, store.created().size());
    if (store.created().size() == 1) {
        CHECK(store.created()[0] == (TextureRef{10, 0, false}));
    }
    if (wall_texture) {
        CHECK(store.ref_of(wall_texture->handle) ==
              (TextureRef{10, 0, false}));
    }

    // Cached: the same record does not make a second texture.
    const std::optional<GpuTexture> wall_again = store.get(10, 0, false);
    CHECK(wall_again.has_value());
    if (wall_again && wall_texture) {
        CHECK_EQ(wall_texture->handle, wall_again->handle);
    }
    CHECK_EQ(1u, store.created().size());

    // Opaque is a separate texture of the same record.
    const std::optional<GpuTexture> wall_opaque = store.get(10, 0, true);
    CHECK(wall_opaque.has_value());
    if (wall_opaque) {
        CHECK_EQ(TextureHandle({2, 1}), wall_opaque->handle);
    }
    CHECK_EQ(2u, store.created().size());
    CHECK_EQ(2, store.texture_count());

    // The animated record: two frames, the second centred in the largest box.
    const std::optional<GpuTexture> animated = store.get(10, 2, false);
    CHECK(animated.has_value());
    if (animated) {
        CHECK_EQ(2, animated->width);
        CHECK_EQ(2, animated->height);
        CHECK_EQ(2, animated->frames);
        CHECK_EQ(50, animated->ms_per_frame);
        CHECK(animated->animated());
        CHECK_EQ(0, animated->frame_at(0));
        CHECK_EQ(0, animated->frame_at(49));
        CHECK_EQ(1, animated->frame_at(50));
        CHECK_EQ(0, animated->frame_at(100));
        CHECK_EQ(1, animated->frame_at(0, 1));
        CHECK_EQ(0, animated->frame_at(50, 1));
    }

    // A record with no frame rate uses the DOS clock's fallback.
    GpuTexture fallback{TextureHandle{7, 1}, 1, 1, 3,
                        GpuTexture::fallback_ms_per_frame};
    CHECK_EQ(0, fallback.frame_at(82));
    CHECK_EQ(1, fallback.frame_at(83));
    CHECK_EQ(2, fallback.frame_at(166));

    // A missing bank has no texture, and is remembered as read.
    CHECK(!store.get(12, 0, false).has_value());
    const std::vector<int> read = store.banks_read();
    CHECK(std::find(read.begin(), read.end(), 10) != read.end());
    CHECK(std::find(read.begin(), read.end(), 12) != read.end());

    // Index 0 becomes the haze colour when drawn opaque.
    std::vector<std::uint8_t> pixels{0, 5, 0};
    TextureStore::opaque_zero(pixels);
    CHECK(pixels == std::vector<std::uint8_t>(
                        {static_cast<std::uint8_t>(HazeTable::haze_index), 5,
                         static_cast<std::uint8_t>(HazeTable::haze_index)}));

    // The HD hook: a whole multiple of the record's size, counted when taken.
    int asked_bank = -1;
    int asked_record = -1;
    bool asked_opaque = false;
    int asked_width = -1;
    store.hd_image = [&](int bank_id, int record_id, bool opaque,
                         int width) -> std::optional<TextureStore::HdImage> {
        asked_bank = bank_id;
        asked_record = record_id;
        asked_opaque = opaque;
        asked_width = width;
        if (bank_id != 10 || record_id != 0) {
            return std::nullopt;
        }
        TextureStore::HdImage image;
        image.width = 4;
        image.height = 8;
        image.rgba.assign(static_cast<std::size_t>(4 * 8 * 4), 200);
        return image;
    };
    const std::optional<TextureStore::HdImage> hd =
        store.hd_image_for(10, 0, false, 2, 2);
    CHECK(hd.has_value());
    CHECK_EQ(10, asked_bank);
    CHECK_EQ(0, asked_record);
    CHECK(!asked_opaque);
    // The record's own width, so a decode can shrink by DETAIL.
    CHECK_EQ(2, asked_width);
    CHECK_EQ(1, store.hd_count());

    // Not a whole multiple of the record's width: no.
    CHECK(!store.hd_image_for(10, 0, false, 3, 3).has_value());
    CHECK_EQ(1, store.hd_count());
    // A bank the hook does not know: no.
    CHECK(!store.hd_image_for(10, 1, false, 2, 2).has_value());
    CHECK_EQ(1, store.hd_count());

    // With no renderer the material hooks are not consulted.
    int materials = 0;
    store.material_of_record = [&](int, int) {
        ++materials;
        return retroeng::render::Surface::matte();
    };
    store.material_of_bank = [&](int) {
        ++materials;
        return retroeng::render::Surface::matte();
    };
    store.track_bank_surface(TextureHandle{40, 1}, 302);
    store.apply_surfaces();
    CHECK_EQ(0, materials);
}

// ---- ModelMesh ---------------------------------------------------------------

void model_mesh_tests() {
    const Folder folder;
    TextureStore textures(nullptr, folder.data());
    const Bytes bytes = words_model();
    const std::optional<Model3D> model = Model3D::parse(bytes);
    CHECK(model.has_value());
    if (!model) {
        return;
    }
    CHECK_EQ(4u, model->faces().size());

    const std::vector<ModelSurface> surfaces = ModelMesh::surfaces(*model, textures);
    CHECK_EQ(4u, surfaces.size());
    if (surfaces.size() != 4) {
        return;
    }

    // Ascending texture words: 7, 128, 1280, 1282.
    CHECK_EQ(77, surfaces[0].key.flat_index);
    CHECK(surfaces[0].key.texture.is_none());
    CHECK(!surfaces[0].texture.has_value());

    // Bank 1 has no file: the face takes the haze colour.
    CHECK_EQ(static_cast<int>(HazeTable::haze_index),
             surfaces[1].key.flat_index);
    CHECK(!surfaces[1].texture.has_value());

    // Bank 10 record 0: the 2 x 2 wall, one frame.
    const std::optional<GpuTexture> wall = textures.get(10, 0, true);
    CHECK(wall.has_value());
    CHECK(surfaces[2].texture.has_value());
    if (wall && surfaces[2].texture) {
        CHECK_EQ(wall->handle, surfaces[2].key.texture);
        CHECK_EQ(2, surfaces[2].texture->width);
        CHECK_EQ(1, surfaces[2].texture->frames);
    }
    CHECK_EQ(3u, surfaces[2].vertices.size());
    CHECK_EQ((std::vector<std::uint32_t>{0, 1, 2}), surfaces[2].indices);
    near_vec(Vec3{0, 1, 0},
             Vertex::unpack_normal(surfaces[2].vertices[0].normal));

    // Bank 10 record 2: the animated record names its frame count.
    const std::optional<GpuTexture> animated = textures.get(10, 2, true);
    CHECK(animated.has_value());
    CHECK(surfaces[3].texture.has_value());
    if (animated && surfaces[3].texture) {
        CHECK_EQ(animated->handle, surfaces[3].key.texture);
        CHECK_EQ(2, surfaces[3].texture->frames);
    }

    // The skin remap: a face of bank `from` takes the same record of bank
    // `to`; the surface key follows the texture made.
    const std::vector<ModelSurface> skinned = ModelMesh::surfaces(
        *model, textures, 0, false, std::pair<int, int>{10, 11});
    CHECK_EQ(4u, skinned.size());
    if (skinned.size() == 4) {
        const std::optional<GpuTexture> other = textures.get(11, 0, true);
        CHECK(other.has_value());
        CHECK(skinned[2].texture.has_value());
        if (other && skinned[2].texture) {
            CHECK_EQ(other->handle, skinned[2].key.texture);
        }
        // A word at or below 0xFF keeps its flat colour whatever the skin.
        CHECK_EQ(77, skinned[0].key.flat_index);
    }

    // A face over an earlier face's corners, facing the same way, is dropped:
    // DOS draws whole polygons, so the earlier one shows and no triangle of the
    // copy fights it (#96). The copy facing the other way stays.
    const std::optional<Model3D> copies = Model3D::parse(duplicate_model());
    CHECK(copies.has_value());
    if (copies) {
        const std::vector<ModelSurface> drawn =
            ModelMesh::surfaces(*copies, textures);
        CHECK_EQ(2u, drawn.size());
        if (drawn.size() == 2) {
            CHECK_EQ(77, drawn[0].key.flat_index);
            CHECK_EQ(3u, drawn[0].vertices.size());
            near_vec(Vec3{0, -1, 0}, drawn[0].normals[0]);
            CHECK_EQ(3u, drawn[1].vertices.size());
        }
    }

    // Outward normal: the stored one when it agrees with the winding, else the
    // winding's.
    const Vec3 square[4] = {{0, 0, 0}, {0, 0, 1}, {1, 0, 1}, {1, 0, 0}};
    near_vec(Vec3{0, 1, 0},
             ModelMesh::outward_normal(square, 4, std::nullopt));
    near_vec(Vec3{0, 1, 0},
             ModelMesh::outward_normal(square, 4, Vec3{0, 1, 0}));
    near_vec(Vec3{0, 1, 0},
             ModelMesh::outward_normal(square, 4, Vec3{0, -1, 0}));
    const Vec3 point[3] = {{1, 1, 1}, {1, 1, 1}, {1, 1, 1}};
    near_vec(Vec3{},
             ModelMesh::outward_normal(point, 3, std::nullopt));

    // Corner normals: faceted keeps each face's own; smooth averages the faces
    // meeting within the angle.
    const Vec3 tilted_normal{
        0.0f, static_cast<float>(std::cos(0.5235987756)),
        static_cast<float>(std::sin(0.5235987756))};
    const std::vector<std::vector<Vec3>> faces = {
        {{0, 0, 0}, {0, 0, 1}, {1, 0, 1}, {1, 0, 0}},
        {{0, 0, 0}, {1, -0.5f, 0.8660254f}, {1, 0, 0}},
    };
    const std::vector<std::optional<Vec3>> stored(2, std::nullopt);

    const std::vector<std::vector<Vec3>> faceted =
        ModelMesh::corner_normals(faces, stored, 0.0f);
    CHECK_EQ(2u, faceted.size());
    CHECK_EQ(4u, faceted[0].size());
    for (const Vec3& n : faceted[0]) {
        near_vec(Vec3{0, 1, 0}, n);
    }
    for (const Vec3& n : faceted[1]) {
        near_vec(tilted_normal, n);
    }

    const std::vector<std::vector<Vec3>> smooth =
        ModelMesh::corner_normals(faces, stored, 55.0f);
    const Vec3 summed = (Vec3{0, 1, 0} + tilted_normal).normalized();
    near_vec(summed, smooth[0][0]);   // (0, 0, 0): shared
    near_vec(Vec3{0, 1, 0}, smooth[0][1]);
    near_vec(Vec3{0, 1, 0}, smooth[0][2]);
    near_vec(summed, smooth[0][3]);   // (1, 0, 0): shared
    near_vec(summed, smooth[1][0]);
    near_vec(tilted_normal, smooth[1][1]);
    near_vec(summed, smooth[1][2]);
    // The same corners of both faces get the same mean.
    near_vec(smooth[0][0], smooth[1][0]);

    // Too sharp to smooth: the faceted normals stay.
    const std::vector<std::vector<Vec3>> sharp =
        ModelMesh::corner_normals(faces, stored, 20.0f);
    near_vec(Vec3{0, 1, 0}, sharp[0][0]);
    near_vec(tilted_normal, sharp[1][0]);

    // Materials: a flat index, or the texture and its frame count.
    const TextureHandle palette{5, 1};
    const retroeng::render::Material flat = ModelMesh::material_for(
        SurfaceKey{TextureHandle{}, 77}, std::nullopt, palette,
        RenderState::solid());
    CHECK(flat.texture.is_none());
    CHECK(flat.index.has_value());
    if (flat.index) {
        CHECK_EQ(77, *flat.index);
    }
    CHECK_EQ(palette, flat.palette);

    GpuTexture texture{TextureHandle{9, 1}, 2, 2, 3, 10};
    const retroeng::render::Material lit = ModelMesh::material_for(
        SurfaceKey{texture.handle, -1}, texture, palette, RenderState::solid(),
        Shading::Lit);
    CHECK_EQ(texture.handle, lit.texture);
    CHECK_EQ(3, lit.frame_count);
    CHECK(!lit.index.has_value());
    CHECK_EQ(Shading::Lit, lit.shading);
}

// ---- StaticBatch -------------------------------------------------------------

void static_batch_tests() {
    const Vec3 up{0, 1, 0};
    const TextureHandle texture_a{3, 1};
    const TextureHandle texture_b{2, 1};
    const ModelSurface a = triangle_surface(texture_a, -1, up);
    const ModelSurface b = triangle_surface(texture_b, -1, up);

    // Placement: positions by the world matrix, normals turned, indices
    // rebased onto the vertices already there.
    std::vector<Vertex> placed;
    std::vector<std::uint32_t> indices;
    const Mat4 world = Mat4::create_translation(Vec3{10, 20, 30});
    StaticBatch::place(a, world,
                       [](const Vec3&, const Vec3&) {
                           return static_cast<std::uint8_t>(7);
                       },
                       placed, indices);
    CHECK_EQ(3u, placed.size());
    CHECK_EQ((std::vector<std::uint32_t>{0, 1, 2}), indices);
    near_vec(Vec3{10, 20, 30}, placed[0].position);
    near_vec(Vec3{11, 20, 30}, placed[1].position);
    near_vec(Vec3{10, 21, 30}, placed[2].position);
    near_vec(up, Vertex::unpack_normal(placed[0].normal));
    CHECK_EQ(Vertex::rgba(255, 255, 255, 7), placed[0].colour);

    StaticBatch::place(a, Mat4::identity(), {}, placed, indices);
    CHECK_EQ(6u, placed.size());
    CHECK_EQ((std::vector<std::uint32_t>{0, 1, 2, 3, 4, 5}), indices);
    CHECK_EQ(Vertex::white, placed[3].colour);

    // Normals are turned by the placement; none stays none.
    near_vec(Vec3{0, 0, 1},
             Vertex::unpack_normal(StaticBatch::place_normal(
                 Vertex::pack_normal(up),
                 Mat4::create_rotation_x(1.5707964f))));
    CHECK_EQ(0u, StaticBatch::place_normal(0, world));

    // Buckets: one per key, in the order opened; the same key appends.
    StaticBatch batch;
    batch.add({a}, Mat4::identity());
    batch.add({b}, Mat4::identity());
    batch.add({a}, Mat4::identity());
    CHECK_EQ(3, batch.placed());
    CHECK_EQ(2u, batch.buckets().size());
    if (batch.buckets().size() == 2) {
        CHECK_EQ(texture_a, batch.buckets()[0].key.texture);
        CHECK_EQ(6u, batch.buckets()[0].vertices.size());
        CHECK_EQ(6u, batch.buckets()[0].indices.size());
        CHECK_EQ((std::vector<std::uint32_t>{0, 1, 2, 3, 4, 5}),
                 batch.buckets()[0].indices);
        CHECK_EQ(texture_b, batch.buckets()[1].key.texture);
        CHECK_EQ(3u, batch.buckets()[1].vertices.size());
    }
    CHECK_EQ(9u, batch.vertices().size());
}

// ---- Terrain -----------------------------------------------------------------

void terrain_tests() {
    // The layout of a missing bank: one 64-texel slot, 8 x 8 of them.
    const AtlasLayout empty = Terrain::layout(nullptr);
    CHECK_EQ(64, empty.slot);
    CHECK_EQ(512, empty.side);
    CHECK_EQ(static_cast<std::size_t>(Terrain::tiles), empty.sizes.size());
    CHECK_EQ((std::pair<int, int>{1, 1}), empty.sizes[0]);

    // The tile bank's layout: the largest tile (128) sets the slot.
    const Folder folder;
    TextureStore textures(nullptr, folder.data());
    const TextureBank* bank = textures.bank(Terrain::tile_bank);
    CHECK(bank != nullptr);
    if (bank != nullptr) {
        const AtlasLayout layout = Terrain::layout(bank);
        CHECK_EQ(128, layout.slot);
        CHECK_EQ(1024, layout.side);
        CHECK_EQ((std::pair<int, int>{8, 4}), layout.sizes[0]);
        CHECK_EQ((std::pair<int, int>{128, 1}), layout.sizes[1]);
        CHECK_EQ((std::pair<int, int>{1, 1}), layout.sizes[2]);
        CHECK_EQ((std::pair<int, int>{1, 1}), layout.sizes[63]);
    }

    // Corner normals: flat ground is +Y; a height that rises one unit per
    // world unit tilts the normal by 45 degrees.
    near_vec(Vec3{0, 1, 0},
             Terrain::corner_normal([](int, int) { return 0.0; }, 5, 7));
    near_vec(Vec3{static_cast<float>(-std::sqrt(0.5)),
                  static_cast<float>(std::sqrt(0.5)),
                  0.0f},
             Terrain::corner_normal(
                 [](int col, int) { return col * 256.0; }, 5, 7));

    std::vector<std::pair<int, int>> sizes(
        static_cast<std::size_t>(Terrain::tiles), {1, 1});
    sizes[0] = {8, 4};

    const auto height = [](int col, int row) {
        return static_cast<double>(col * 1000 + row);
    };
    const TerrainCells cells{3, 5, 2, 3};
    const TerrainGeometry geometry =
        Terrain::geometry(height, [](int, int) { return 0; }, sizes, 64, 512,
                          cells);
    CHECK_EQ(24u, geometry.vertices.size());
    CHECK_EQ(36u, geometry.indices.size());
    CHECK_EQ((std::vector<std::uint32_t>{0, 1, 2, 0, 2, 3}),
             std::vector<std::uint32_t>(geometry.indices.begin(),
                                        geometry.indices.begin() + 6));

    // Cell (3, 5): world x = col * 256, z = row * 256 - 65536.
    near_vec(Vec3{768, static_cast<float>(height(3, 5)), -64256},
             geometry.vertices[0].position);
    near_vec(Vec3{1024, static_cast<float>(height(4, 5)), -64256},
             geometry.vertices[1].position);
    near_vec(Vec3{1024, static_cast<float>(height(4, 6)), -64000},
             geometry.vertices[2].position);
    near_vec(Vec3{768, static_cast<float>(height(3, 6)), -64000},
             geometry.vertices[3].position);

    // Tile 0 with no turn: half a texel in from the slot's corner, the tile's
    // own size across.
    near_uv(Vec2{0.5f / 512.0f, 0.5f / 512.0f}, geometry.vertices[0].uv);
    near_uv(Vec2{7.5f / 512.0f, 0.5f / 512.0f}, geometry.vertices[1].uv);
    near_uv(Vec2{7.5f / 512.0f, 3.5f / 512.0f}, geometry.vertices[2].uv);
    near_uv(Vec2{0.5f / 512.0f, 3.5f / 512.0f}, geometry.vertices[3].uv);

    // One chunk under 16 x 16 cells, its box the cell corners' extents.
    CHECK_EQ(1u, geometry.chunks.size());
    if (geometry.chunks.size() == 1) {
        const skynet::TerrainChunk& chunk = geometry.chunks[0];
        CHECK_EQ(0, chunk.first);
        CHECK_EQ(36, chunk.count);
        near_vec(Vec3{768, 3005, -64256}, chunk.min);
        near_vec(Vec3{1280, 5008, -63488}, chunk.max);
        near_vec(Vec3{1024, 4006.5f, -63872}, chunk.centre());
        CHECK(near(chunk.radius(),
                   retroeng::distance(chunk.min, chunk.max) / 2.0f));
    }

    // One orientation bit turns the tile a quarter turn: (x, y) -> (1 - y, x).
    const TerrainGeometry turned =
        Terrain::geometry(height, [](int, int) { return 0x40; }, sizes, 64, 512,
                          TerrainCells{0, 0, 1, 1});
    CHECK_EQ(4u, turned.vertices.size());
    near_uv(Vec2{7.5f / 512.0f, 0.5f / 512.0f}, turned.vertices[0].uv);
    near_uv(Vec2{7.5f / 512.0f, 3.5f / 512.0f}, turned.vertices[1].uv);
    near_uv(Vec2{0.5f / 512.0f, 3.5f / 512.0f}, turned.vertices[2].uv);
    near_uv(Vec2{0.5f / 512.0f, 0.5f / 512.0f}, turned.vertices[3].uv);

    // Chunks cut every 16 cells: 20 x 20 cells make 16 x 16, 4 x 16, 16 x 4
    // and 4 x 4 pieces.
    const TerrainGeometry big =
        Terrain::geometry([](int, int) { return 0.0; },
                          [](int, int) { return 0; }, sizes, 64, 512,
                          TerrainCells{0, 0, 20, 20});
    CHECK_EQ(20u * 20u * 6u, big.indices.size());
    CHECK_EQ(4u, big.chunks.size());
    if (big.chunks.size() == 4) {
        CHECK_EQ(0, big.chunks[0].first);
        CHECK_EQ(16 * 16 * 6, big.chunks[0].count);
        CHECK_EQ(16 * 16 * 6, big.chunks[1].first);
        CHECK_EQ(4 * 16 * 6, big.chunks[1].count);
        CHECK_EQ(16 * 16 * 6 + 4 * 16 * 6, big.chunks[2].first);
        CHECK_EQ(16 * 4 * 6, big.chunks[2].count);
        CHECK_EQ(16 * 16 * 6 + 4 * 16 * 6 + 16 * 4 * 6, big.chunks[3].first);
        CHECK_EQ(4 * 4 * 6, big.chunks[3].count);
    }
}

// ---- Level queries -----------------------------------------------------------

void level_query_tests() {
    const Bytes palette_bytes = game_palette();
    const std::optional<Palette> palette =
        Palette::parse(ByteSpan{palette_bytes.data()});
    CHECK(palette.has_value());
    if (palette) {
        // 6-bit 32 expands to 130; index 0x11 is the sky.
        const Vec4 sky = Level::clear_colour(*palette);
        near(130.0f / 255.0f, sky.x);
        near(130.0f / 255.0f, sky.y);
        near(130.0f / 255.0f, sky.z);
        near(1.0f, sky.w);
    }

    CHECK(skynet::DuskMaps::contains(250));
    CHECK(skynet::DuskMaps::contains(259));
    CHECK(skynet::DuskMaps::contains(260));
    CHECK(skynet::DuskMaps::contains(274));
    CHECK(skynet::DuskMaps::contains(280));
    CHECK(!skynet::DuskMaps::contains(249));
    CHECK(!skynet::DuskMaps::contains(290));

    // DOS (0x64000, -0x3e800, 0x32000) -> (x, -y, -z), normalised.
    const Vec3 moon = Level::moon_direction();
    near(1.0f, moon.length());
    CHECK(moon.x > 0.0f);
    CHECK(moon.y > 0.0f);
    CHECK(moon.z < 0.0f);
    near(409600.0f / 665600.0f, moon.x);
    near(256000.0f / 665600.0f, moon.y);
    near(-204800.0f / 665600.0f, moon.z);

    // The depth cue: outdoors the haze rows from the cue start to the far clip,
    // nothing beyond; indoors a clip at an unchanged shade; nothing else.
    CHECK(!Level::cue_of(false, 0.0f, 100.0f, std::nullopt).has_value());
    const std::optional<retroeng::render::Fog> haze =
        Level::cue_of(true, 10.0f, 100.0f, std::nullopt);
    CHECK(haze.has_value());
    if (haze) {
        near(10.0f, haze->start);
        near(100.0f, haze->end);
        near(static_cast<float>(HazeTable::steps - 1), haze->first_level);
        near(0.0f, haze->last_level);
        CHECK(haze->beyond == retroeng::render::FogBeyond::Clip);
    }
    const std::optional<retroeng::render::Fog> clip =
        Level::cue_of(false, 0.0f, 0.0f, 50.0f);
    CHECK(clip.has_value());
    if (clip) {
        near(49.0f, clip->start);
        near(50.0f, clip->end);
        near(static_cast<float>(HazeTable::steps - 1), clip->first_level);
        near(static_cast<float>(HazeTable::steps - 1), clip->last_level);
        CHECK(clip->beyond == retroeng::render::FogBeyond::Clip);
    }

    // The enhanced water grade: the blend form of the fit past the plane, its
    // shimmer in frame pixels (1440 lines: 4 px reads aside, no DOS-pixel
    // blocks at the water's edges), never coarser than DOS's 200 lines.
    const retroeng::render::PlaneGrade grade =
        Level::water_grade(Vec4{0.5f, 0.25f, 1.0f, 0.2f}, 207.0f, 3, 1440);
    near(1.0f, grade.plane.normal.y);
    near(-207.0f, grade.plane.d);
    near_vec(Vec3{0.8f, 0.8f, 0.8f}, grade.scale);
    near_vec(Vec3{0.1f, 0.05f, 0.2f}, grade.offset);
    CHECK_EQ(1440 / Level::water_ripple_px, grade.shimmer_lines);
    CHECK_EQ(3, grade.step);
    CHECK_EQ(Level::water_shimmer_lines,
             Level::water_grade(Vec4{}, 0.0f, 0, 240).shimmer_lines);
}

// ---- Baked buckets and the world mesh ----------------------------------------

void block_bucket_tests() {
    BlockBucket bucket;
    bucket.key = BlockKey{std::nullopt, 7};
    bucket.vertices.resize(3);
    bucket.indices = {0, 1, 2};

    // The pieces become the batch's culling chunks.
    BlockBucket pieced = bucket;
    pieced.pieces.push_back(
        skynet::baking::BlockPiece{1, 2, 5, 6, Vec3{0, 0, 0},
                                         Vec3{1, 1, 1}});
    const std::vector<retroeng::render::MeshChunk> chunks =
        Level::chunks_of(pieced);
    CHECK_EQ(1u, chunks.size());
    if (chunks.size() == 1) {
        CHECK_EQ(5, chunks[0].first);
        CHECK_EQ(6, chunks[0].count);
        near_vec(Vec3{0, 0, 0}, chunks[0].bounds.min);
        near_vec(Vec3{1, 1, 1}, chunks[0].bounds.max);
    }
    CHECK(Level::chunks_of(bucket).empty());

    // Same key: the robots' vertices and indices follow the props', pieces
    // shifted past the props' index count.
    BlockBucket robots = bucket;
    robots.vertices.resize(3);
    robots.pieces.push_back(
        skynet::baking::BlockPiece{0, 0, 0, 3, Vec3{0, 0, 0},
                                         Vec3{1, 1, 1}});
    const std::vector<BlockBucket> merged = Level::merge({bucket}, {robots});
    CHECK_EQ(1u, merged.size());
    if (merged.size() == 1) {
        CHECK_EQ(6u, merged[0].vertices.size());
        CHECK_EQ((std::vector<std::uint32_t>{0, 1, 2, 3, 4, 5}),
                 merged[0].indices);
        CHECK_EQ(1u, merged[0].pieces.size());
        if (merged[0].pieces.size() == 1) {
            CHECK_EQ(3, merged[0].pieces[0].first);
            CHECK_EQ(3, merged[0].pieces[0].count);
        }
    }

    // A robot key the props do not have keeps its bucket, at the end.
    BlockBucket alone = bucket;
    alone.key = BlockKey{std::nullopt, 9};
    const std::vector<BlockBucket> appended =
        Level::merge({bucket}, {robots, alone});
    CHECK_EQ(2u, appended.size());
    if (appended.size() == 2) {
        CHECK_EQ(9, appended[1].key.flat);
    }
}

void level_without_tests() {
    using skynet::baking::BlockPiece;
    using skynet::SurfaceKey;

    const SurfaceKey key{TextureHandle{4, 1}, -1};
    BlockBucket bucket;
    bucket.key = BlockKey{std::nullopt, -1};
    bucket.vertices = {
        Vertex{Vec3{0, 0, 0}, Vec2{}}, Vertex{Vec3{1, 0, 0}, Vec2{}},
        Vertex{Vec3{0, 0, 1}, Vec2{}}, Vertex{Vec3{10, 0, 0}, Vec2{}},
        Vertex{Vec3{11, 0, 0}, Vec2{}}, Vertex{Vec3{10, 0, 1}, Vec2{}},
    };
    bucket.indices = {0, 1, 2, 3, 4, 5};
    bucket.pieces = {
        BlockPiece{0, 0, 0, 3, Vec3{0, 0, 0}, Vec3{1, 0, 1}},
        BlockPiece{1, 0, 3, 3, Vec3{10, 0, 0}, Vec3{11, 0, 1}},
    };

    // The first triangle's three corners (quantized) hide it; the second
    // stays, its piece moved to the front of the new index list.
    const auto corner = [&key](int x, int y, int z) {
        return Level::HiddenCorner{key, x, y, z};
    };
    std::set<Level::HiddenCorner> hidden{
        corner(0, 0, 0), corner(8, 0, 0), corner(0, 0, 8),
    };
    BlockBucket kept = Level::without(bucket, key, hidden);
    CHECK_EQ((std::vector<std::uint32_t>{3, 4, 5}), kept.indices);
    CHECK_EQ(1u, kept.pieces.size());
    if (kept.pieces.size() == 1) {
        CHECK_EQ(1, kept.pieces[0].cell_x);
        CHECK_EQ(0, kept.pieces[0].first);
        CHECK_EQ(3, kept.pieces[0].count);
        near_vec(Vec3{10, 0, 0}, kept.pieces[0].min);
        near_vec(Vec3{11, 0, 1}, kept.pieces[0].max);
    }
    // Two hidden corners and one visible: the triangle stays.
    std::set<Level::HiddenCorner> partial{corner(0, 0, 0), corner(8, 0, 0)};
    CHECK_EQ(bucket.indices, Level::without(bucket, key, partial).indices);
    // Another texture's corners never match.
    std::set<Level::HiddenCorner> other_key;
    for (const Level::HiddenCorner& c : hidden) {
        other_key.insert(Level::HiddenCorner{
            SurfaceKey{TextureHandle{5, 1}, -1}, c.x, c.y, c.z});
    }
    CHECK_EQ(bucket.indices, Level::without(bucket, key, other_key).indices);
    // Nothing hidden: the bucket comes back unchanged.
    CHECK_EQ(bucket.indices, Level::without(bucket, key, {}).indices);

    // Corners closer than 1/8 world unit match (MathF.Round, ties to even):
    // 1.0625 * 8 = 8.5 -> 8, 1.0626 * 8 = 8.5008 -> 9.
    BlockBucket near_bucket;
    near_bucket.vertices = {
        Vertex{Vec3{1.0625f, 0, 0}, Vec2{}},
        Vertex{Vec3{1.0625f, 0, 0}, Vec2{}},
        Vertex{Vec3{1.0625f, 0, 0}, Vec2{}},
        Vertex{Vec3{1.0626f, 0, 0}, Vec2{}},
        Vertex{Vec3{1.0626f, 0, 0}, Vec2{}},
        Vertex{Vec3{1.0626f, 0, 0}, Vec2{}},
    };
    near_bucket.indices = {0, 1, 2, 3, 4, 5};
    const BlockBucket near_kept =
        Level::without(near_bucket, key, {corner(8, 0, 0)});
    CHECK_EQ((std::vector<std::uint32_t>{3, 4, 5}), near_kept.indices);
    CHECK(near_kept.pieces.empty());

    // No pieces (a bucket without map cells): the kept triangles are appended
    // in order.
    BlockBucket plain = bucket;
    plain.pieces.clear();
    CHECK_EQ((std::vector<std::uint32_t>{3, 4, 5}),
             Level::without(plain, key, hidden).indices);
}

// ---- Synthetic maps ----------------------------------------------------------

constexpr int map_file_grid_offset = MapFile::grid_offset;

/// A 1 x 1 map whose cell 0 chain starts at `first_entity`; `outdoor` is the
/// byte at 0x2344.
Bytes map_header(std::uint32_t first_entity, std::uint32_t outdoor = 0) {
    Bytes bytes;
    bytes.u32(0)
        .u32(1)
        .u32(1)
        .u32(map_file_grid_offset)
        .u32(0xFFFFFFFF);
    bytes.pad_to(0x233C).u32(0).zeros(4).u32(outdoor);
    bytes.pad_to(map_file_grid_offset).u32(first_entity);
    return bytes;
}

/// One entity block (25 bytes) with its sub-record offset, `next` chaining the
/// cell's entities; returns the block's file offset.
int map_head(Bytes& bytes, std::uint32_t next, int x, int y, int z,
             std::uint8_t flags) {
    const int at = static_cast<int>(bytes.size());
    const auto sub = static_cast<std::uint32_t>(at + 25);
    bytes.u32(next)
        .u32(0)
        .u32(static_cast<std::uint32_t>(x))
        .u32(static_cast<std::uint32_t>(y))
        .u32(static_cast<std::uint32_t>(z))
        .u8(flags)
        .u32(sub);
    return at;
}

/// A variant-3 sub-record: sprite index, param16, param8, state, link, act.
void sprite_sub(Bytes& bytes, int sprite_index) {
    bytes.u16(sprite_index).u16(0).u8(0).u8(0).u32(0).u8(0);
}

/// The sprite index of a bank-299 marker of type `type`.
int marker_index(int type) { return 299 * 128 + type; }

/// A map with two 30-type border markers: (1024, -1024) and (2048, 0).
Bytes marker_map() {
    constexpr int first = map_file_grid_offset + 4;
    constexpr int second = first + 36;
    Bytes bytes = map_header(static_cast<std::uint32_t>(first));
    map_head(bytes, static_cast<std::uint32_t>(second), 1024, 0, -1024, 3);
    sprite_sub(bytes, marker_index(30));
    map_head(bytes, 0, 2048, 0, 0, 3);
    sprite_sub(bytes, marker_index(30));
    return bytes;
}

/// A map with one bank-10 record-2 sprite at (100, 200, 300).
Bytes sprite_map() {
    Bytes bytes = map_header(static_cast<std::uint32_t>(map_file_grid_offset + 4));
    map_head(bytes, 0, 100, 200, 300, 3);
    sprite_sub(bytes, 10 * 128 + 2);
    return bytes;
}

void terrain_crop_tests() {
    const Bytes bytes = marker_map();
    const std::optional<MapFile> map = MapFile::parse(ByteSpan{bytes.data()});
    CHECK(map.has_value());
    if (!map) {
        return;
    }
    CHECK_EQ(2u, map->entities().size());
    if (map->entities().size() == 2) {
        CHECK(map->entities()[0].is_marker());
        CHECK_EQ(30, map->entities()[0].marker_type);
    }

    // The markers' box, grown by the view margin, then by the entity pad;
    // rows are offset by WldTerrain::ZFlipK and clamped to 255.
    const TerrainCells cells = MapBaker::terrain_crop(*map);
    CHECK_EQ(0, cells.col);
    CHECK_EQ(141, cells.row);
    CHECK_EQ(123, cells.width);
    CHECK_EQ(114, cells.height);

    // No border box: the whole field, all zeros.
    const Bytes plain = sprite_map();
    const std::optional<MapFile> dry = MapFile::parse(ByteSpan{plain.data()});
    CHECK(dry.has_value());
    if (dry) {
        const TerrainCells all = MapBaker::terrain_crop(*dry);
        CHECK_EQ(0, all.col);
        CHECK_EQ(0, all.row);
        CHECK_EQ(0, all.width);
        CHECK_EQ(0, all.height);
    }
}

void map_baker_tests() {
    const Folder folder;
    const Bytes bytes = sprite_map();
    const std::optional<MapFile> map = MapFile::parse(ByteSpan{bytes.data()});
    CHECK(map.has_value());
    if (!map) {
        return;
    }

    const std::optional<skynet::baking::MapBlock> block =
        MapBaker::bake(folder.data(), 3, &*map);
    CHECK(block.has_value());
    if (!block) {
        return;
    }

    CHECK_EQ(3, block->number);
    CHECK(!block->outdoor);
    CHECK_EQ(0, block->mesh_instances);
    CHECK_EQ(0, block->enemy_count);
    CHECK_EQ(1, block->sprite_count);
    CHECK_EQ(0, block->pickup_count);
    CHECK_EQ(0, block->model_count);
    CHECK(block->missing.empty());
    CHECK(block->missing_robots.empty());
    CHECK(block->world.empty());
    CHECK(block->robots.empty());
    CHECK(block->dynamic.empty());
    CHECK(block->colliders.empty());
    CHECK(!block->terrain.has_value());

    // The sprite's texture was made once, and the group is its index/phase.
    CHECK_EQ(1u, block->sprite_textures.size());
    if (block->sprite_textures.size() == 1) {
        CHECK(block->sprite_textures[0] == (TextureRef{10, 2, false}));
    }
    CHECK_EQ(1u, block->sprites.size());
    if (block->sprites.size() == 1) {
        const skynet::baking::BlockSpriteGroup& group =
            block->sprites[0];
        CHECK_EQ(10 * 128 + 2, group.index);
        CHECK_EQ(1u, group.sprites.size());
        if (group.sprites.size() == 1) {
            const skynet::baking::BlockSprite& sprite = group.sprites[0];
            // 2 x 2 texels at sprite scale 1: 2 x 2 world units, centred
            // on the record indoors (DOS 0x136f3f mode 1).
            near_vec(Vec3{100.0f, -200.0f, -300.0f}, sprite.centre);
            near(2.0f, sprite.size.x);
            near(2.0f, sprite.size.y);
            CHECK_EQ(map->entities()[0].file_offset, sprite.offset);
        }
    }
}

/// The installed game's own data, when SKYNET_TEST_DATA names its folder
/// (skipped otherwise): a whole map bakes with no GPU.
void real_data_tests() {
#if defined(_MSC_VER)
    char* value = nullptr;
    std::size_t length = 0;
    const bool found =
        _dupenv_s(&value, &length, "SKYNET_TEST_DATA") == 0 && value != nullptr;
    const std::string dir = found ? value : std::string();
    std::free(value);
#else
    const char* value = std::getenv("SKYNET_TEST_DATA");
    const std::string dir = value != nullptr ? value : std::string();
#endif
    if (dir.empty()) {
        return;
    }
    const std::unique_ptr<GameData> data = GameData::open(dir);
    CHECK(data != nullptr);
    if (!data) {
        return;
    }

    const std::optional<skynet::baking::MapBlock> block =
        MapBaker::bake(*data, 210);
    CHECK(block.has_value());
    if (!block) {
        return;
    }
    CHECK_EQ(210, block->number);
    CHECK(block->mesh_instances > 0);
    CHECK(block->sprite_count > 0);
    CHECK(!block->world.empty());
    CHECK(!block->colliders.empty());
    CHECK(block->model_count > 0);
}

}  // namespace

TEST_SUITE("level") {

TEST_CASE("level: texture store tests") {
    texture_store_tests();
}

TEST_CASE("level: model mesh tests") {
    model_mesh_tests();
}

TEST_CASE("level: static batch tests") {
    static_batch_tests();
}

TEST_CASE("level: terrain tests") {
    terrain_tests();
}

TEST_CASE("level: level query tests") {
    level_query_tests();
}

TEST_CASE("level: block bucket tests") {
    block_bucket_tests();
}

TEST_CASE("level: level without tests") {
    level_without_tests();
}

TEST_CASE("level: terrain crop tests") {
    terrain_crop_tests();
}

TEST_CASE("level: map baker tests") {
    map_baker_tests();
}

TEST_CASE("level: real data tests") {
    real_data_tests();
}

}  // TEST_SUITE

}  // namespace skynet_tests
