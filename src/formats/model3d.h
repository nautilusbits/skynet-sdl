#pragma once

// Port of SkyNet.Formats/Model3D.cs: an XnGine v2.x .3D model (ported there
// from the Godot port's mesh_3d.gd parser; the ArrayMesh building is left to
// the renderer, with triangle_fan and face_uvs as helpers). Vertices stay raw
// (s32, DOS axes, 1/256 world unit); faces stay polygons.

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "formats/bytes.h"

namespace skynet::formats {

/// A .3D vertex or stored normal, raw s32 in DOS axes (Y down). Vertices are
/// 1/256 world unit.
struct ModelVertex {
    int x = 0;
    int y = 0;
    int z = 0;

    bool operator==(const ModelVertex& other) const {
        return x == other.x && y == other.y && z == other.z;
    }
};

struct Vec3f {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;

    bool operator==(const Vec3f& other) const {
        return x == other.x && y == other.y && z == other.z;
    }
};

struct Vec2f {
    float x = 0.0f;
    float y = 0.0f;

    bool operator==(const Vec2f& other) const {
        return x == other.x && y == other.y;
    }
};

/// One 16-byte frame-table entry. Only vertex_offset is understood.
struct ModelFrameEntry {
    std::uint32_t vertex_offset = 0;
    std::uint32_t uv_offset = 0;
    std::uint32_t aux_offset = 0;
    std::uint16_t word12 = 0;
    std::uint16_t word14 = 0;

    bool operator==(const ModelFrameEntry& other) const {
        return vertex_offset == other.vertex_offset &&
               uv_offset == other.uv_offset &&
               aux_offset == other.aux_offset && word12 == other.word12 &&
               word14 == other.word14;
    }
};

/// One polygon of a .3D model, as stored: vertex indices in file order
/// (counter-clockwise from the visible side), the texture word and the raw
/// per-vertex (du, dv).
struct ModelFace {
    /// Position in the file's face array (faces the parser skipped leave gaps).
    int source_index = 0;
    int file_offset = 0;
    /// +1, meaning unknown (0 in the files checked).
    std::uint8_t unknown1 = 0;
    /// +2: texture type, bank = >> 7, record = & 0x7F.
    std::uint16_t texture = 0;
    /// +4, meaning unknown (0 in the files checked).
    std::uint32_t unknown4 = 0;
    std::vector<int> indices;
    /// Per vertex, 1/16 texel: point 0 absolute, points 1 and 2 deltas, later
    /// points ignored by the engine.
    std::vector<std::int16_t> du;
    std::vector<std::int16_t> dv;
    /// The stored face normal from the list at header 0x34, when that list
    /// lies inside the file.
    std::optional<ModelVertex> stored_normal;

    int vertex_count() const { return static_cast<int>(indices.size()); }
    int texture_bank() const { return texture >> 7; }
    int texture_record() const { return texture & 0x7F; }
    /// Texture <= 0xFF: banks 0/1 ("Solid Colors"), a flat palette colour.
    bool is_solid_colour() const { return texture <= 0xFF; }
};

class Model3D {
public:
    static constexpr double vertex_scale = 1.0 / 256.0;
    static constexpr int header_size = 0x40;
    static constexpr int frame_entry_size = 16;
    static constexpr int max_frames = 4096;
    static constexpr int max_frame_vertices = 2'000'000;
    static constexpr int max_frame_corners = 4'000'000;

    /// At least 48 bytes and "v2.1" .. "v2.7".
    static bool looks_valid(ByteSpan bytes);
    /// Face vertex reference to index: /12 (byte offset) for v2.6/v2.7, /4 for
    /// v2.1-v2.5.
    static int face_vertex_divisor(ByteSpan bytes);

    /// Parse a model. nullopt when the magic is wrong, a count is 0, the face
    /// array offset is out of range, or frame 0's vertices are. A later bad or
    /// repeated frame ends the frame list; a bad face is skipped and the next
    /// one read at the real stride (no vertex-count cap).
    static std::optional<Model3D> parse(ByteSpan bytes);

    /// The face's triangles as corner positions into ModelFace::indices: a fan
    /// (0, k, k+1) in stored order.
    static std::vector<std::array<int, 3>> triangle_fan(const ModelFace& face);

    /// Texture coordinates for every vertex of a face (texture-space, 1 = the
    /// texture's size): point 0 absolute, points 1 and 2 chained deltas, points
    /// 3.. from the affine map of points 0-2 extended over the (coplanar)
    /// positions of `frame`.
    std::vector<Vec2f> face_uvs(const ModelFace& face, int texture_width,
                                int texture_height, int frame = 0) const;

    /// The face's winding normal (b - a) x (c - a) in Y-up axes, normalised
    /// (the visible side).
    Vec3f face_normal(const ModelFace& face, int frame = 0) const;

    /// World units, Y up: (x, -y, -z) / 256, a rotation (Rx 180 deg) so the
    /// winding is kept.
    static Vec3f to_y_up(const ModelVertex& vertex);

    const std::string& version() const { return version_; }
    /// The raw header (0x40 bytes, or what the file has).
    const std::vector<std::uint8_t>& header() const { return header_; }
    /// Vertices per frame (+4).
    int vertex_count() const { return vertex_count_; }
    /// Faces the header announces (+8); faces() may hold fewer.
    int face_count_field() const { return face_count_field_; }
    /// +0x10 frame count (0 = static) and +0x14 frame table offset, as stored.
    std::uint32_t frame_count_field() const { return frame_count_field_; }
    std::uint32_t frame_table_offset() const { return frame_table_offset_; }
    /// +0x30: the vertex block cursor (not always frame 0; ignored when a
    /// frame table exists).
    std::uint32_t vertex_block_offset() const { return vertex_block_offset_; }
    /// +0x34: the per-face normal list.
    std::uint32_t normals_offset() const { return normals_offset_; }
    /// +0x3C: the face array.
    std::uint32_t faces_offset() const { return faces_offset_; }
    /// The frame table, when the file has a valid one (else empty: frames are
    /// packed from +0x30).
    const std::vector<ModelFrameEntry>& frame_table() const {
        return frame_table_;
    }
    /// Vertex blocks, one per frame (at least one). Faces and UVs are shared
    /// by all frames.
    const std::vector<std::vector<ModelVertex>>& frames() const {
        return frames_;
    }
    const std::vector<ModelVertex>& vertices() const { return frames_[0]; }
    const std::vector<ModelFace>& faces() const { return faces_; }
    /// Faces read but dropped: fewer than 3 vertices, or a vertex index out of
    /// range.
    int skipped_faces() const { return skipped_faces_; }

private:
    Model3D() = default;

    std::string version_;
    std::vector<std::uint8_t> header_;
    int vertex_count_ = 0;
    int face_count_field_ = 0;
    std::uint32_t frame_count_field_ = 0;
    std::uint32_t frame_table_offset_ = 0;
    std::uint32_t vertex_block_offset_ = 0;
    std::uint32_t normals_offset_ = 0;
    std::uint32_t faces_offset_ = 0;
    std::vector<ModelFrameEntry> frame_table_;
    std::vector<std::vector<ModelVertex>> frames_;
    std::vector<ModelFace> faces_;
    int skipped_faces_ = 0;
};

}  // namespace skynet::formats
