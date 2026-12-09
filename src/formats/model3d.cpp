#include "formats/model3d.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <limits>
#include <utility>

namespace skynet::formats {
namespace {

constexpr int64_t k_max_vertices = Model3D::max_frame_vertices;
constexpr int64_t k_max_corners = Model3D::max_frame_corners;

std::uint32_t u32(ByteSpan bytes, std::int64_t offset) {
    if (offset < 0 ||
        offset + 4 > static_cast<std::int64_t>(bytes.size)) {
        return 0;
    }
    return read_u32(bytes, static_cast<std::size_t>(offset));
}

int s32(ByteSpan bytes, std::int64_t offset) {
    return static_cast<std::int32_t>(u32(bytes, offset));
}

Vec3f subtract(const Vec3f& a, const Vec3f& b) {
    return Vec3f{a.x - b.x, a.y - b.y, a.z - b.z};
}

Vec3f scale(const Vec3f& value, float factor) {
    return Vec3f{value.x * factor, value.y * factor, value.z * factor};
}

float dot(const Vec3f& a, const Vec3f& b) {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

Vec3f cross(const Vec3f& a, const Vec3f& b) {
    return Vec3f{a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z,
                 a.x * b.y - a.y * b.x};
}

}  // namespace

bool Model3D::looks_valid(ByteSpan bytes) {
    return bytes.size >= 48 && bytes[0] == 'v' && bytes[1] == '2' &&
           bytes[2] == '.' && bytes[3] >= '1' && bytes[3] <= '7';
}

int Model3D::face_vertex_divisor(ByteSpan bytes) {
    return bytes[3] >= '6' ? 12 : 4;
}

Vec3f Model3D::to_y_up(const ModelVertex& vertex) {
    const float x = static_cast<float>(vertex.x * vertex_scale);
    const float y = static_cast<float>(vertex.y * vertex_scale);
    const float z = static_cast<float>(vertex.z * vertex_scale);
    return Vec3f{x, -y, -z};
}

std::optional<Model3D> Model3D::parse(ByteSpan bytes) {
    if (!looks_valid(bytes)) {
        return std::nullopt;
    }
    const auto size = static_cast<std::int64_t>(bytes.size);
    const std::uint32_t vc_field = u32(bytes, 4);
    const std::uint32_t fc_field = u32(bytes, 8);
    const std::uint32_t frame_count = u32(bytes, 0x10);
    const std::uint32_t table_off = u32(bytes, 0x14);
    const std::uint32_t v30 = u32(bytes, 0x30);
    const std::uint32_t n34 = size >= 0x38 ? u32(bytes, 0x34) : 0;
    const std::uint32_t faces_off = u32(bytes, 0x3C);

    if (vc_field == 0 || fc_field == 0 ||
        vc_field > static_cast<std::uint32_t>(
                       std::numeric_limits<int>::max() / 12) ||
        fc_field > static_cast<std::uint32_t>(
                       std::numeric_limits<int>::max())) {
        return std::nullopt;
    }
    if (faces_off < 48 || static_cast<std::int64_t>(faces_off) > size) {
        return std::nullopt;
    }
    const int vc = static_cast<int>(vc_field);
    const int fc = static_cast<int>(fc_field);
    const std::int64_t stride = static_cast<std::int64_t>(vc) * 12;

    std::vector<std::int64_t> offsets;
    std::vector<ModelFrameEntry> table;
    const bool have_table =
        frame_count > 0 && frame_count <= max_frames && table_off >= 64 &&
        static_cast<std::int64_t>(table_off) +
                static_cast<std::int64_t>(frame_count) * frame_entry_size <=
            size;
    if (have_table) {
        table.reserve(frame_count);
        offsets.reserve(frame_count);
        for (std::uint32_t i = 0; i < frame_count; ++i) {
            const int o = static_cast<int>(table_off) +
                          static_cast<int>(i) * frame_entry_size;
            ModelFrameEntry entry;
            entry.vertex_offset = u32(bytes, o);
            entry.uv_offset = u32(bytes, o + 4);
            entry.aux_offset = u32(bytes, o + 8);
            entry.word12 = read_u16(bytes, static_cast<std::size_t>(o) + 12);
            entry.word14 = read_u16(bytes, static_cast<std::size_t>(o) + 14);
            table.push_back(entry);
            // The Godot port keeps these in an int32 array: an offset >= 2^31
            // goes negative and fails.
            offsets.push_back(
                static_cast<std::int32_t>(entry.vertex_offset));
        }
    } else {
        if (v30 < 48 || static_cast<std::int64_t>(v30) >= size ||
            static_cast<std::int64_t>(faces_off) <=
                static_cast<std::int64_t>(v30)) {
            return std::nullopt;
        }
        const std::int64_t vertex_bytes =
            static_cast<std::int64_t>(faces_off) - v30;
        if (vertex_bytes < stride || vertex_bytes % stride != 0) {
            return std::nullopt;
        }
        const std::int64_t count =
            std::min(vertex_bytes / stride, static_cast<std::int64_t>(max_frames));
        for (std::int64_t i = 0; i < count; ++i) {
            offsets.push_back(static_cast<std::int64_t>(v30) + i * stride);
        }
    }

    std::vector<std::vector<ModelVertex>> frames;
    std::vector<std::int64_t> seen;
    for (std::size_t fi = 0; fi < offsets.size(); ++fi) {
        const std::int64_t base = offsets[fi];
        if (base < 48 || base + stride > size ||
            std::find(seen.begin(), seen.end(), base) != seen.end() ||
            static_cast<std::int64_t>(fi + 1) * vc > k_max_vertices) {
            if (fi == 0) {
                return std::nullopt;
            }
            break;
        }
        seen.push_back(base);
        std::vector<ModelVertex> vertices;
        vertices.reserve(static_cast<std::size_t>(vc));
        for (int i = 0; i < vc; ++i) {
            const std::int64_t o = base + static_cast<std::int64_t>(i) * 12;
            vertices.push_back(
                ModelVertex{s32(bytes, o), s32(bytes, o + 4),
                            s32(bytes, o + 8)});
        }
        frames.push_back(std::move(vertices));
    }

    const bool have_normals =
        n34 >= header_size &&
        static_cast<std::int64_t>(n34) +
                static_cast<std::int64_t>(fc) * 12 <=
            size;
    const int divisor = face_vertex_divisor(bytes);
    std::vector<ModelFace> faces;
    int skipped = 0;
    std::int64_t off = faces_off;
    for (int fi = 0; fi < fc; ++fi) {
        if (off + 8 > size) {
            break;
        }
        const int face_vertices = bytes[static_cast<std::size_t>(off)];
        const std::int64_t face_stride =
            8 + static_cast<std::int64_t>(face_vertices) * 8;
        if (off + face_stride > size) {
            break;
        }
        const int face_offset = static_cast<int>(off);
        off += face_stride;
        if (face_vertices < 3) {
            ++skipped;
            continue;
        }

        ModelFace face;
        bool ok = true;
        for (int k = 0; k < face_vertices; ++k) {
            const int p = face_offset + 8 + k * 8;
            const std::uint64_t index =
                static_cast<std::uint64_t>(u32(bytes, p)) /
                static_cast<std::uint64_t>(divisor);
            if (index >= static_cast<std::uint64_t>(vc)) {
                ok = false;
                break;
            }
            face.indices.push_back(static_cast<int>(index));
            face.du.push_back(read_i16(bytes, static_cast<std::size_t>(p) + 4));
            face.dv.push_back(read_i16(bytes, static_cast<std::size_t>(p) + 6));
        }
        if (!ok) {
            ++skipped;
            continue;
        }

        face.source_index = fi;
        face.file_offset = face_offset;
        face.unknown1 = bytes[static_cast<std::size_t>(face_offset) + 1];
        face.texture = read_u16(
            bytes, static_cast<std::size_t>(face_offset) + 2);
        face.unknown4 = u32(bytes, static_cast<std::int64_t>(face_offset) + 4);
        if (have_normals) {
            const std::int64_t no =
                static_cast<std::int64_t>(n34) +
                static_cast<std::int64_t>(fi) * 12;
            face.stored_normal = ModelVertex{s32(bytes, no), s32(bytes, no + 4),
                                            s32(bytes, no + 8)};
        }
        faces.push_back(std::move(face));
    }

    // The Godot port's corner budget: keep only as many frames as fit (at
    // least one).
    std::int64_t corners = 0;
    for (const ModelFace& face : faces) {
        corners += (face.vertex_count() - 2) * 3;
    }
    if (corners > 0 &&
        static_cast<std::int64_t>(frames.size()) * corners > k_max_corners) {
        const auto keep = static_cast<std::size_t>(
            std::max<std::int64_t>(1, k_max_corners / corners));
        if (keep < frames.size()) {
            frames.erase(frames.begin() + static_cast<std::ptrdiff_t>(keep),
                         frames.end());
        }
    }

    Model3D model;
    model.version_.assign(reinterpret_cast<const char*>(bytes.data), 4);
    const std::size_t header_bytes =
        static_cast<std::size_t>(std::min<std::int64_t>(size, header_size));
    model.header_.assign(bytes.data, bytes.data + header_bytes);
    model.vertex_count_ = vc;
    model.face_count_field_ = fc;
    model.frame_count_field_ = frame_count;
    model.frame_table_offset_ = table_off;
    model.vertex_block_offset_ = v30;
    model.normals_offset_ = n34;
    model.faces_offset_ = faces_off;
    model.frame_table_ = std::move(table);
    model.frames_ = std::move(frames);
    model.faces_ = std::move(faces);
    model.skipped_faces_ = skipped;
    return model;
}

std::vector<std::array<int, 3>> Model3D::triangle_fan(
    const ModelFace& face) {
    std::vector<std::array<int, 3>> triangles;
    for (int k = 1; k < face.vertex_count() - 1; ++k) {
        triangles.push_back({0, k, k + 1});
    }
    return triangles;
}

std::vector<Vec2f> Model3D::face_uvs(const ModelFace& face, int texture_width,
                                     int texture_height, int frame) const {
    if (texture_width <= 0) {
        texture_width = 64;
    }
    if (texture_height <= 0) {
        texture_height = 64;
    }
    const float dx = static_cast<float>(texture_width) * 16.0f;
    const float dy = static_cast<float>(texture_height) * 16.0f;
    const std::vector<ModelVertex>& verts =
        frame > 0 && frame < static_cast<int>(frames_.size()) ? frames_[frame]
                                                               : frames_[0];

    const int n = face.vertex_count();
    std::vector<Vec2f> uv(static_cast<std::size_t>(n));
    int u = 0;
    int v = 0;
    for (int k = 0; k < std::min(n, 3); ++k) {
        if (k == 0) {
            u = face.du[0];
            v = face.dv[0];
        } else {
            u += face.du[static_cast<std::size_t>(k)];
            v += face.dv[static_cast<std::size_t>(k)];
        }
        uv[static_cast<std::size_t>(k)] = Vec2f{
            static_cast<float>(u) / dx, static_cast<float>(v) / dy};
    }

    if (n > 3) {
        const Vec3f a = to_y_up(verts[face.indices[0]]);
        const Vec3f v0 = subtract(to_y_up(verts[face.indices[1]]), a);
        const Vec3f v1 = subtract(to_y_up(verts[face.indices[2]]), a);
        const float d00 = dot(v0, v0);
        const float d01 = dot(v0, v1);
        const float d11 = dot(v1, v1);
        const float denom = d00 * d11 - d01 * d01;
        const Vec2f uv_a = uv[0];
        const Vec2f uv_ab{uv[1].x - uv_a.x, uv[1].y - uv_a.y};
        const Vec2f uv_ac{uv[2].x - uv_a.x, uv[2].y - uv_a.y};
        for (int k = 3; k < n; ++k) {
            if (std::fabs(denom) < 1e-9f) {
                uv[static_cast<std::size_t>(k)] = uv_a;
                continue;
            }
            const Vec3f v2 = subtract(to_y_up(verts[face.indices[k]]), a);
            const float d20 = dot(v2, v0);
            const float d21 = dot(v2, v1);
            const float s = (d11 * d20 - d01 * d21) / denom;
            const float t = (d00 * d21 - d01 * d20) / denom;
            uv[static_cast<std::size_t>(k)] = Vec2f{
                uv_a.x + uv_ab.x * s + uv_ac.x * t,
                uv_a.y + uv_ab.y * s + uv_ac.y * t};
        }
    }
    return uv;
}

Vec3f Model3D::face_normal(const ModelFace& face, int frame) const {
    const std::vector<ModelVertex>& verts =
        frame > 0 && frame < static_cast<int>(frames_.size()) ? frames_[frame]
                                                               : frames_[0];
    const Vec3f a = to_y_up(verts[face.indices[0]]);
    const Vec3f n = cross(subtract(to_y_up(verts[face.indices[1]]), a),
                          subtract(to_y_up(verts[face.indices[2]]), a));
    if (n.x == 0.0f && n.y == 0.0f && n.z == 0.0f) {
        return n;
    }
    const float length = std::sqrt(dot(n, n));
    return scale(n, 1.0f / length);
}

}  // namespace skynet::formats
