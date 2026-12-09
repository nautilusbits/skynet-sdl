#include "support/test_support.h"

#include <cmath>
#include <cstdint>
#include <optional>
#include <tuple>
#include <vector>

#include "support/bytes_builder.h"
#include "formats/model3d.h"

namespace skynet_tests {

using skynet::formats::ByteSpan;
using skynet::formats::Model3D;
using skynet::formats::ModelFace;
using skynet::formats::ModelVertex;

namespace {

/// Header for a model; offsets are filled in by the caller.
Bytes header(const char* version, int verts, int faces,
             std::uint32_t frames = 0, std::uint32_t table = 0,
             std::uint32_t v30 = 0, std::uint32_t n34 = 0,
             std::uint32_t f3c = 0) {
    Bytes bytes;
    bytes.ascii(version)
        .u32(static_cast<std::uint32_t>(verts))
        .u32(static_cast<std::uint32_t>(faces))
        .u32(0)
        .u32(frames)
        .u32(table)
        .zeros(0x30 - 0x18)
        .u32(v30)
        .u32(n34)
        .u32(0)
        .u32(f3c);
    return bytes;
}

void vert(Bytes& bytes, int x, int y, int z) {
    bytes.u32(static_cast<std::uint32_t>(x))
        .u32(static_cast<std::uint32_t>(y))
        .u32(static_cast<std::uint32_t>(z));
}

void face(Bytes& bytes, int texture, int ref_scale,
          const std::vector<std::tuple<int, std::int16_t, std::int16_t>>& v) {
    bytes.u8(static_cast<int>(v.size()))
        .u8(0)
        .u16(texture)
        .u32(0);
    for (const auto& [index, du, dv] : v) {
        bytes.u32(static_cast<std::uint32_t>(index * ref_scale))
            .u16(static_cast<std::uint16_t>(du))
            .u16(static_cast<std::uint16_t>(dv));
    }
}

void static_model_with_normals_and_an_uncapped_face() {
    // 9 vertices on a plane (8 around + 1), one 9-gon, one bad face (index
    // 99), one triangle.
    const int verts = 0x40;
    const int faces = verts + 9 * 12;
    const int normals = faces + (8 + 9 * 8) + (8 + 3 * 8) * 2;
    Bytes bytes = header("v2.7", 9, 3, 0, 0, verts, normals, faces);
    for (int i = 0; i < 9; ++i) {
        vert(bytes, 256 * i, 0, i % 2 == 0 ? 0 : 512);
    }

    std::vector<std::tuple<int, std::int16_t, std::int16_t>> big;
    for (int i = 0; i < 9; ++i) {
        big.emplace_back(i, 0, 0);
    }
    face(bytes, 300 * 128 + 5, 12, big);
    face(bytes, 7, 12, {{0, 0, 0}, {99, 0, 0}, {1, 0, 0}});
    face(bytes, 0x80, 12, {{2, 16, 32}, {3, 0, 0}, {4, 0, 0}});
    CHECK_EQ(static_cast<std::size_t>(normals), bytes.size());

    // One stored normal per face, the skipped one included.
    vert(bytes, 0, 1, 0);
    vert(bytes, 0, 2, 0);
    vert(bytes, 0, 3, 0);

    const std::optional<Model3D> model = Model3D::parse(bytes);
    CHECK(model.has_value());
    if (!model) {
        return;
    }

    CHECK_EQ(1u, model->frames().size());
    CHECK_EQ(2u, model->faces().size());
    CHECK_EQ(1, model->skipped_faces());

    const ModelFace& large = model->faces()[0];
    CHECK_EQ(9, large.vertex_count());
    CHECK_EQ(300, large.texture_bank());
    CHECK_EQ(5, large.texture_record());
    CHECK(!large.is_solid_colour());
    CHECK(large.stored_normal.has_value());
    if (large.stored_normal) {
        CHECK_EQ((ModelVertex{0, 1, 0}), *large.stored_normal);
    }

    const ModelFace& triangle = model->faces()[1];
    CHECK_EQ(2, triangle.source_index);
    CHECK(triangle.is_solid_colour());
    CHECK(triangle.stored_normal.has_value());
    if (triangle.stored_normal) {
        CHECK_EQ((ModelVertex{0, 3, 0}), *triangle.stored_normal);
    }

    ModelFace square;
    square.indices = {5, 6, 7, 8};
    CHECK_EQ((std::vector<std::array<int, 3>>{{0, 1, 2}, {0, 2, 3}}),
             Model3D::triangle_fan(square));
    CHECK_EQ(7u, Model3D::triangle_fan(large).size());

    const auto up = Model3D::to_y_up(model->vertices()[1]);
    CHECK_EQ(1.0f, up.x);
    CHECK_EQ(0.0f, up.y);
    CHECK_EQ(-2.0f, up.z);
}

void frame_table_wins_over_the_0x30_cursor() {
    // 2 frames of 3 vertices, stored in reverse order; 0x30 points at frame 1.
    const int table = 0x40;
    const int f1 = table + 32;
    const int f0 = f1 + 36;
    const int faces = f0 + 36;
    Bytes bytes = header("v2.6", 3, 1, 2, table, f1, 0, faces);
    bytes.u32(static_cast<std::uint32_t>(f0)).u32(0).u32(0).u16(0).u16(0);
    bytes.u32(static_cast<std::uint32_t>(f1)).u32(0).u32(0).u16(0).u16(0);
    for (int i = 0; i < 3; ++i) {
        vert(bytes, 1, 1, 1);
    }
    vert(bytes, 0, 0, 0);
    vert(bytes, 256, 0, 0);
    vert(bytes, 0, 0, 256);
    face(bytes, 0, 12, {{0, 0, 0}, {1, 0, 0}, {2, 0, 0}});

    const std::optional<Model3D> model = Model3D::parse(bytes);
    CHECK(model.has_value());
    if (!model) {
        return;
    }
    CHECK_EQ(2u, model->frames().size());
    CHECK_EQ((ModelVertex{256, 0, 0}), model->frames()[0][1]);
    CHECK_EQ((ModelVertex{1, 1, 1}), model->frames()[1][0]);
    CHECK_EQ(static_cast<std::uint32_t>(f0),
             model->frame_table()[0].vertex_offset);
}

void legacy_packed_frames_use_quarter_references() {
    const int v = 0x40;
    const int faces = v + 2 * 36;
    Bytes bytes = header("v2.1", 3, 1, 0, 0, v, 0, faces);
    for (int f = 0; f < 2; ++f) {
        vert(bytes, f, 0, 0);
        vert(bytes, 256, 0, 0);
        vert(bytes, 0, 256, 0);
    }
    face(bytes, 0, 4, {{2, 0, 0}, {1, 0, 0}, {0, 0, 0}});

    const std::optional<Model3D> model = Model3D::parse(bytes);
    CHECK(model.has_value());
    if (!model) {
        return;
    }
    CHECK_EQ(2u, model->frames().size());
    CHECK(model->frame_table().empty());
    CHECK_EQ((std::vector<int>{2, 1, 0}), model->faces()[0].indices);
    CHECK_EQ(1, model->frames()[1][0].x);
}

void uvs_extend_the_first_three_points() {
    // A unit square (256 units = 1 world unit, scale irrelevant to
    // barycentrics).
    const int v = 0x40;
    const int faces = v + 4 * 12;
    Bytes bytes = header("v2.7", 4, 1, 0, 0, v, 0, faces);
    vert(bytes, 0, 0, 0);
    vert(bytes, 256, 0, 0);
    vert(bytes, 256, 0, 256);
    vert(bytes, 0, 0, 256);
    face(bytes, 300 * 128, 12,
         {{0, 0, 0}, {1, 64 * 16, 0}, {2, 0, 64 * 16}, {3, 12345, -999}});

    const std::optional<Model3D> model = Model3D::parse(bytes);
    CHECK(model.has_value());
    if (!model) {
        return;
    }
    const std::vector<skynet::formats::Vec2f> uv =
        model->face_uvs(model->faces()[0], 64, 64);
    CHECK_EQ(4u, uv.size());
    if (uv.size() == 4) {
        CHECK_EQ(0.0f, uv[0].x);
        CHECK_EQ(0.0f, uv[0].y);
        CHECK_EQ(1.0f, uv[1].x);
        CHECK_EQ(0.0f, uv[1].y);
        CHECK_EQ(1.0f, uv[2].x);
        CHECK_EQ(1.0f, uv[2].y);
        CHECK(std::fabs(uv[3].x - 0.0f) < 1e-5f);
        CHECK(std::fabs(uv[3].y - 1.0f) < 1e-5f);
    }
}

void rejects_bad_files() {
    const std::vector<std::uint8_t> zeros(100, 0);
    CHECK(!Model3D::parse(ByteSpan{zeros}).has_value());

    Bytes bad_version = header("v2.8", 3, 1, 0, 0, 0x40, 0, 0x64);
    bad_version.pad_to(0x80);
    CHECK(!Model3D::parse(bad_version).has_value());

    Bytes no_vertices = header("v2.7", 0, 1, 0, 0, 0x40, 0, 0x64);
    no_vertices.pad_to(0x80);
    CHECK(!Model3D::parse(no_vertices).has_value());

    // The vertex block is not a whole number of frames.
    Bytes partial = header("v2.7", 3, 1, 0, 0, 0x40, 0, 0x50);
    partial.pad_to(0x80);
    CHECK(!Model3D::parse(partial).has_value());
}

}  // namespace

TEST_SUITE("model3d") {

TEST_CASE("model3d: static model with normals and an uncapped face") {
    static_model_with_normals_and_an_uncapped_face();
}

TEST_CASE("model3d: frame table wins over the 0x30 cursor") {
    frame_table_wins_over_the_0x30_cursor();
}

TEST_CASE("model3d: legacy packed frames use quarter references") {
    legacy_packed_frames_use_quarter_references();
}

TEST_CASE("model3d: uvs extend the first three points") {
    uvs_extend_the_first_three_points();
}

TEST_CASE("model3d: rejects bad files") {
    rejects_bad_files();
}

}  // TEST_SUITE

}  // namespace skynet_tests
