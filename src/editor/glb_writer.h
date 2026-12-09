#pragma once

// Port of SkyNet.Edit/GlbWriter.cs: a small glTF 2.0 binary (.glb) writer
// (Khronos glTF 2.0 specification): one buffer, the accessors, meshes with
// morph targets, nodes, a skin, materials with embedded PNG images and the
// named animations (morph weights, joint translation and rotation) a
// GltfExport needs.
//
//   GLB = header 12 B | JSON chunk (space-padded) | BIN chunk (zero-padded)
//         views -> accessors
//
// The JSON is laid out exactly as System.Text.Json's Utf8JsonWriter writes it
// (compact, keys in the same order) and every number keeps the writer's
// formatting: floats go out with the shortest round-trip digits of the float.

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "retroeng/core/json.h"
#include "retroeng/core/math.h"

namespace skynet::editor {

using retroeng::JsonWriter;
using retroeng::Mat4;
using retroeng::Quat;
using retroeng::Vec2;
using retroeng::Vec3;
using retroeng::Vec4;

/// One glTF file's build: a buffer, its views and accessors, materials with
/// embedded PNGs, meshes, nodes, skins and animations.
class GlbWriter {
public:
    /// A triangle list: accessors of positions, texture coordinates (null:
    /// untextured), indices, its material, morph targets and, when skinned,
    /// its joints and weights.
    struct Primitive {
        int positions = 0;
        std::optional<int> uvs;
        int indices = 0;
        int material = 0;
        std::vector<int> targets;
        std::optional<int> joints{};
        std::optional<int> weights{};
    };

    /// What an animation channel drives (glTF 2.0, 5.5.1).
    enum class ChannelPath { Weights, Translation, Rotation };

    /// How a sampler goes between keys: Step shows a DOS frame whole, Linear
    /// moves a joint.
    enum class Interpolation { Step, Linear };

    /// Whether an accessor's data is vertex data (ARRAY_BUFFER) or a plain
    /// data view.
    enum class ViewTarget { None, Vertices };

    enum class Bounds { None, MinMax };

    int mesh_count() const { return static_cast<int>(meshes_.size()); }

    // ---- data ----

    /// Vec3 floats with their box: vertex positions and morph deltas (glTF
    /// requires the box for both) or, with `target` none, translation keys.
    int vec3s(const std::vector<Vec3>& values,
              ViewTarget target = ViewTarget::Vertices);

    int vec2s(const std::vector<Vec2>& values);

    int indices(const std::vector<std::uint32_t>& values);

    /// `count` zero vec3s without data (glTF: an accessor with no buffer view
    /// is zeros): a morph target that leaves its primitive where it is.
    int zeros3(int count);

    /// Four joint indices per vertex (JOINTS_0).
    int joints4(const std::vector<std::uint16_t>& values);

    /// Vec4 floats: skin weights (WEIGHTS_0, `target` the vertices) or
    /// rotation keys.
    int vec4s(const std::vector<Vec4>& values, ViewTarget target);

    /// Matrices (inverse bind). Row-vector memory order is glTF's
    /// column-major one.
    int mat4s(const std::vector<Mat4>& values);

    /// Scalars (animation times and weights); `bounds`: with min and max
    /// (times need them).
    int scalars(const std::vector<float>& values, Bounds bounds);

    // ---- materials ----

    /// A material: the base colour (linear) times the PNG's colours when one
    /// is given; not metallic, fully rough (glTF's defaults would make it
    /// metal).
    int material(std::string name, Vec4 colour,
                 const std::optional<std::vector<std::uint8_t>>& png =
                     std::nullopt);

    // ---- scene ----

    /// A mesh; every primitive has as many morph targets as `target_names`
    /// (one per extra frame).
    int mesh(std::string name, std::vector<Primitive> primitives,
             std::vector<std::string> target_names);

    /// A node, under `parent` when given (else a scene root); its mesh drawn
    /// with `skin` when given.
    int node(std::string name, std::optional<int> mesh,
             std::optional<int> parent = std::nullopt,
             Vec3 translation = Vec3{},
             std::optional<Quat> rotation = std::nullopt,
             std::optional<int> skin = std::nullopt);

    /// A skin of `joints` (nodes; the first is the skeleton's root) and their
    /// inverse bind matrices.
    int skin(std::string name, const std::vector<int>& joints,
             int inverse_binds);

    /// A channel of animation `animation` (begun by its first channel): the
    /// node's `path` over the time accessor.
    void animate(std::string animation, int node, ChannelPath path, int times,
                 int values, Interpolation interpolation);

    // ---- file ----

    /// The `.glb`: the nodes without a parent make the one scene.
    std::vector<std::uint8_t> build();

private:
    struct Channel {
        int node = 0;
        ChannelPath path = ChannelPath::Weights;
        int input = 0;
        int output = 0;
        Interpolation interpolation = Interpolation::Step;
    };

    struct MeshDef {
        std::string name;
        std::vector<Primitive> primitives;
        std::vector<std::string> target_names;
    };

    struct NodeDef {
        std::string name;
        std::optional<int> mesh;
        Vec3 translation;
        Quat rotation;
        std::optional<int> skin;
        std::vector<int> children;
    };

    struct Animation {
        std::string name;
        std::vector<Channel> channels;
    };

    static int padded(int length);

    int view(const void* bytes, std::size_t size, std::optional<int> target);

    int accessor(std::optional<int> view, int component, int count,
                 const char* type, const std::vector<float>* min = nullptr,
                 const std::vector<float>* max = nullptr);

    int texture(const std::vector<std::uint8_t>& png);

    std::string json() const;

    std::vector<std::uint8_t> bin_;
    // The JSON objects, written in the order they were begun.
    std::vector<std::function<void(JsonWriter&)>> views_;
    std::vector<std::function<void(JsonWriter&)>> accessors_;
    std::vector<std::function<void(JsonWriter&)>> materials_;
    std::vector<std::function<void(JsonWriter&)>> images_;
    std::vector<std::function<void(JsonWriter&)>> textures_;
    std::vector<MeshDef> meshes_;
    std::vector<NodeDef> nodes_;
    std::vector<std::function<void(JsonWriter&)>> skins_;
    /// The animations by name, in the order they were begun.
    std::vector<Animation> animations_;
};

}  // namespace skynet::editor
