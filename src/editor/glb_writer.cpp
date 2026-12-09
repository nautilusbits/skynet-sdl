#include "editor/glb_writer.h"

#include <algorithm>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace skynet::editor {
namespace {

constexpr std::uint32_t magic = 0x46546C67;
constexpr std::uint32_t version = 2;
constexpr std::uint32_t chunk_json = 0x4E4F534A;
constexpr std::uint32_t chunk_bin = 0x004E4942;
constexpr int header_size = 12;
constexpr int chunk_header_size = 8;
constexpr int align_bytes = 4;
// Component types and buffer-view targets (glTF 2.0, 3.6.2 and 5.11).
constexpr int float_type = 5126;
constexpr int unsigned_short = 5123;
constexpr int unsigned_int = 5125;
constexpr int array_buffer = 34962;
constexpr int element_array_buffer = 34963;
// Sampler filters and wrap (glTF 2.0, 5.26): nearest keeps the DOS texels
// sharp.
constexpr int nearest = 9728;
constexpr int nearest_mipmap_nearest = 9984;
constexpr int repeat = 10497;
constexpr const char* generator = "SkyNetEdit .3D export";

static_assert(sizeof(Vec2) == 2 * sizeof(float), "Vec2 packs as two floats");
static_assert(sizeof(Vec3) == 3 * sizeof(float), "Vec3 packs as three floats");
static_assert(sizeof(Vec4) == 4 * sizeof(float), "Vec4 packs as four floats");
static_assert(sizeof(Mat4) == 16 * sizeof(float), "Mat4 packs as 16 floats");
static_assert(sizeof(std::uint16_t) == 2, "a joint index is a u16");
static_assert(sizeof(std::uint32_t) == 4, "an index is a u32");

void write_u32(std::vector<std::uint8_t>& bytes, std::size_t at,
               std::uint32_t value) {
    for (int i = 0; i < 4; ++i) {
        bytes[at + static_cast<std::size_t>(i)] =
            static_cast<std::uint8_t>((value >> (8 * i)) & 0xFFu);
    }
}

/// A float as System.Text.Json writes it: the shortest round-trip digits of
/// the float. The engine's JsonWriter formats doubles, so the shortest float
/// text is read back as a double first; that double's own shortest text is
/// the same digits (a shorter one would round-trip the float too).
double json_float(float value) {
    char buffer[64];
    const auto written =
        std::to_chars(buffer, buffer + sizeof(buffer), value);
    if (written.ec != std::errc()) {
        throw std::invalid_argument("cannot write a JSON number");
    }

    double parsed = 0.0;
    const auto read = std::from_chars(buffer, written.ptr, parsed);
    if (read.ec != std::errc() || read.ptr != written.ptr) {
        throw std::invalid_argument("cannot write a JSON number");
    }
    return parsed;
}

void write_float_value(JsonWriter& writer, float value) {
    writer.write_number_value(json_float(value));
}

void write_float_array(JsonWriter& writer, const std::vector<float>& values) {
    writer.write_start_array();
    for (const float value : values) {
        write_float_value(writer, value);
    }
    writer.write_end_array();
}

void write_floats(JsonWriter& writer, const char* name,
                  const std::vector<float>& values) {
    writer.write_property_name(name);
    write_float_array(writer, values);
}

void write_ints(JsonWriter& writer, const char* name,
                const std::vector<int>& values) {
    writer.write_property_name(name);
    writer.write_start_array();
    for (const int value : values) {
        writer.write_number_value(value);
    }
    writer.write_end_array();
}

void write_objects(
    JsonWriter& writer, const char* name,
    const std::vector<std::function<void(JsonWriter&)>>& items) {
    if (items.empty()) {
        return;
    }

    writer.write_property_name(name);
    writer.write_start_array();
    for (const auto& write : items) {
        writer.write_start_object();
        write(writer);
        writer.write_end_object();
    }
    writer.write_end_array();
}

}  // namespace

int GlbWriter::padded(int length) {
    return (length + align_bytes - 1) & ~(align_bytes - 1);
}

int GlbWriter::vec3s(const std::vector<Vec3>& values, ViewTarget target) {
    const float max_float = std::numeric_limits<float>::max();
    Vec3 lo{max_float, max_float, max_float};
    Vec3 hi{-max_float, -max_float, -max_float};
    for (const Vec3& value : values) {
        lo = retroeng::min(lo, value);
        hi = retroeng::max(hi, value);
    }

    const int view_index =
        view(values.data(), values.size() * sizeof(Vec3),
             target == ViewTarget::Vertices ? std::optional<int>(array_buffer)
                                            : std::nullopt);
    const std::vector<float> minimum = {lo.x, lo.y, lo.z};
    const std::vector<float> maximum = {hi.x, hi.y, hi.z};
    return accessor(view_index, float_type,
                    static_cast<int>(values.size()), "VEC3", &minimum,
                    &maximum);
}

int GlbWriter::vec2s(const std::vector<Vec2>& values) {
    const int view_index = view(values.data(), values.size() * sizeof(Vec2),
                                array_buffer);
    return accessor(view_index, float_type,
                    static_cast<int>(values.size()), "VEC2");
}

int GlbWriter::indices(const std::vector<std::uint32_t>& values) {
    const int view_index = view(values.data(), values.size() * sizeof(std::uint32_t),
                                element_array_buffer);
    return accessor(view_index, unsigned_int,
                    static_cast<int>(values.size()), "SCALAR");
}

int GlbWriter::zeros3(int count) {
    const std::vector<float> zero = {0.0f, 0.0f, 0.0f};
    return accessor(std::nullopt, float_type, count, "VEC3", &zero, &zero);
}

int GlbWriter::joints4(const std::vector<std::uint16_t>& values) {
    const int view_index =
        view(values.data(), values.size() * sizeof(std::uint16_t),
             array_buffer);
    return accessor(view_index, unsigned_short,
                    static_cast<int>(values.size() / 4), "VEC4");
}

int GlbWriter::vec4s(const std::vector<Vec4>& values, ViewTarget target) {
    const int view_index =
        view(values.data(), values.size() * sizeof(Vec4),
             target == ViewTarget::Vertices ? std::optional<int>(array_buffer)
                                            : std::nullopt);
    return accessor(view_index, float_type,
                    static_cast<int>(values.size()), "VEC4");
}

int GlbWriter::mat4s(const std::vector<Mat4>& values) {
    const int view_index = view(values.data(), values.size() * sizeof(Mat4),
                                std::nullopt);
    return accessor(view_index, float_type,
                    static_cast<int>(values.size()), "MAT4");
}

int GlbWriter::scalars(const std::vector<float>& values, Bounds bounds) {
    const int view_index =
        view(values.data(), values.size() * sizeof(float), std::nullopt);
    if (bounds == Bounds::None || values.empty()) {
        return accessor(view_index, float_type,
                        static_cast<int>(values.size()), "SCALAR");
    }

    float lo = std::numeric_limits<float>::max();
    float hi = -std::numeric_limits<float>::max();
    for (const float value : values) {
        lo = std::min(lo, value);
        hi = std::max(hi, value);
    }

    const std::vector<float> minimum = {lo};
    const std::vector<float> maximum = {hi};
    return accessor(view_index, float_type,
                    static_cast<int>(values.size()), "SCALAR", &minimum,
                    &maximum);
}

int GlbWriter::material(
    std::string name, Vec4 colour,
    const std::optional<std::vector<std::uint8_t>>& png) {
    const std::optional<int> texture_index =
        png ? std::optional<int>(texture(*png)) : std::nullopt;
    materials_.push_back(
        [name = std::move(name), colour, texture_index](JsonWriter& writer) {
            writer.write_string("name", name);
            writer.write_property_name("pbrMetallicRoughness");
            writer.write_start_object();
            const std::vector<float> base = {colour.x, colour.y, colour.z,
                                             colour.w};
            write_floats(writer, "baseColorFactor", base);
            if (texture_index) {
                writer.write_property_name("baseColorTexture");
                writer.write_start_object();
                writer.write_number("index", *texture_index);
                writer.write_end_object();
            }
            writer.write_number("metallicFactor", 0);
            writer.write_number("roughnessFactor", 1);
            writer.write_end_object();
        });
    return static_cast<int>(materials_.size()) - 1;
}

int GlbWriter::texture(const std::vector<std::uint8_t>& png) {
    const int view_index = view(png.data(), png.size(), std::nullopt);
    images_.push_back([view_index](JsonWriter& writer) {
        writer.write_number("bufferView", view_index);
        writer.write_string("mimeType", "image/png");
    });
    const int image = static_cast<int>(images_.size()) - 1;
    textures_.push_back([image](JsonWriter& writer) {
        writer.write_number("sampler", 0);
        writer.write_number("source", image);
    });
    return static_cast<int>(textures_.size()) - 1;
}

int GlbWriter::mesh(std::string name, std::vector<Primitive> primitives,
                    std::vector<std::string> target_names) {
    meshes_.push_back(
        MeshDef{std::move(name), std::move(primitives), std::move(target_names)});
    return static_cast<int>(meshes_.size()) - 1;
}

int GlbWriter::node(std::string name, std::optional<int> mesh,
                    std::optional<int> parent, Vec3 translation,
                    std::optional<Quat> rotation, std::optional<int> skin) {
    NodeDef definition;
    definition.name = std::move(name);
    definition.mesh = mesh;
    definition.translation = translation;
    definition.rotation = rotation.value_or(Quat::identity());
    definition.skin = skin;
    nodes_.push_back(std::move(definition));
    const int index = static_cast<int>(nodes_.size()) - 1;
    if (parent) {
        nodes_[static_cast<std::size_t>(*parent)].children.push_back(index);
    }
    return index;
}

int GlbWriter::skin(std::string name, const std::vector<int>& joints,
                    int inverse_binds) {
    skins_.push_back([name = std::move(name), joints,
                      inverse_binds](JsonWriter& writer) {
        writer.write_string("name", name);
        writer.write_number("inverseBindMatrices", inverse_binds);
        writer.write_number("skeleton", joints.empty() ? 0 : joints.front());
        write_ints(writer, "joints", joints);
    });
    return static_cast<int>(skins_.size()) - 1;
}

void GlbWriter::animate(std::string animation, int node, ChannelPath path,
                        int times, int values,
                        Interpolation interpolation) {
    auto found = std::find_if(
        animations_.begin(), animations_.end(),
        [&animation](const Animation& item) { return item.name == animation; });
    if (found == animations_.end()) {
        animations_.push_back(Animation{std::move(animation), {}});
        found = animations_.end() - 1;
    }
    found->channels.push_back(
        Channel{node, path, times, values, interpolation});
}

int GlbWriter::view(const void* bytes, std::size_t size,
                    std::optional<int> target) {
    const int offset = static_cast<int>(bin_.size());
    if (size > 0) {
        const auto* first = static_cast<const std::uint8_t*>(bytes);
        bin_.insert(bin_.end(), first, first + size);
    }
    while (bin_.size() % static_cast<std::size_t>(align_bytes) != 0) {
        bin_.push_back(0);
    }

    const int length = static_cast<int>(size);
    views_.push_back([offset, length, target](JsonWriter& writer) {
        writer.write_number("buffer", 0);
        writer.write_number("byteOffset", offset);
        writer.write_number("byteLength", length);
        if (target) {
            writer.write_number("target", *target);
        }
    });
    return static_cast<int>(views_.size()) - 1;
}

int GlbWriter::accessor(std::optional<int> view_index, int component,
                        int count, const char* type,
                        const std::vector<float>* min,
                        const std::vector<float>* max) {
    const std::string type_text(type);
    const bool bounded = min != nullptr && max != nullptr;
    const std::vector<float> minimum = bounded ? *min : std::vector<float>{};
    const std::vector<float> maximum = bounded ? *max : std::vector<float>{};
    accessors_.push_back([view_index, component, count, type_text, minimum,
                          maximum, bounded](JsonWriter& writer) {
        if (view_index) {
            writer.write_number("bufferView", *view_index);
        }
        writer.write_number("componentType", component);
        writer.write_number("count", count);
        writer.write_string("type", type_text);
        if (bounded) {
            write_floats(writer, "min", minimum);
            write_floats(writer, "max", maximum);
        }
    });
    return static_cast<int>(accessors_.size()) - 1;
}

std::vector<std::uint8_t> GlbWriter::build() {
    const std::string text = json();
    const int json_length = padded(static_cast<int>(text.size()));
    const int bin_length = padded(static_cast<int>(bin_.size()));
    const int total = header_size + chunk_header_size + json_length +
                      (bin_length > 0 ? chunk_header_size + bin_length : 0);
    std::vector<std::uint8_t> glb(static_cast<std::size_t>(total), 0);

    write_u32(glb, 0, magic);
    write_u32(glb, 4, version);
    write_u32(glb, 8, static_cast<std::uint32_t>(total));

    // The JSON chunk is padded with spaces, the binary one with zeros.
    std::size_t at = header_size;
    write_u32(glb, at, static_cast<std::uint32_t>(json_length));
    write_u32(glb, at + 4, chunk_json);
    at += chunk_header_size;
    if (!text.empty()) {
        std::memcpy(glb.data() + at, text.data(), text.size());
    }
    std::fill(glb.begin() + static_cast<std::ptrdiff_t>(at + text.size()),
              glb.begin() + static_cast<std::ptrdiff_t>(at + json_length),
              static_cast<std::uint8_t>(' '));
    at += static_cast<std::size_t>(json_length);
    if (bin_length == 0) {
        return glb;
    }

    write_u32(glb, at, static_cast<std::uint32_t>(bin_length));
    write_u32(glb, at + 4, chunk_bin);
    at += chunk_header_size;
    if (!bin_.empty()) {
        std::memcpy(glb.data() + at, bin_.data(), bin_.size());
    }
    return glb;
}

std::string GlbWriter::json() const {
    JsonWriter writer;
    writer.write_start_object();

    writer.write_property_name("asset");
    writer.write_start_object();
    writer.write_string("version", "2.0");
    writer.write_string("generator", generator);
    writer.write_end_object();

    writer.write_number("scene", 0);
    writer.write_property_name("scenes");
    writer.write_start_array();
    writer.write_start_object();
    std::vector<bool> is_child(nodes_.size(), false);
    for (const NodeDef& node_definition : nodes_) {
        for (const int child : node_definition.children) {
            is_child[static_cast<std::size_t>(child)] = true;
        }
    }
    std::vector<int> roots;
    for (std::size_t i = 0; i < nodes_.size(); ++i) {
        if (!is_child[i]) {
            roots.push_back(static_cast<int>(i));
        }
    }
    write_ints(writer, "nodes", roots);
    writer.write_end_object();
    writer.write_end_array();

    writer.write_property_name("nodes");
    writer.write_start_array();
    for (const NodeDef& node_definition : nodes_) {
        writer.write_start_object();
        writer.write_string("name", node_definition.name);
        if (node_definition.mesh) {
            writer.write_number("mesh", *node_definition.mesh);
        }
        if (node_definition.skin) {
            writer.write_number("skin", *node_definition.skin);
        }
        if (node_definition.translation != Vec3{}) {
            const std::vector<float> translation = {
                node_definition.translation.x, node_definition.translation.y,
                node_definition.translation.z};
            write_floats(writer, "translation", translation);
        }
        if (!(node_definition.rotation == Quat::identity())) {
            const Quat turned = retroeng::normalize(node_definition.rotation);
            const std::vector<float> rotation = {turned.x, turned.y, turned.z,
                                                 turned.w};
            write_floats(writer, "rotation", rotation);
        }
        if (!node_definition.children.empty()) {
            write_ints(writer, "children", node_definition.children);
        }
        writer.write_end_object();
    }
    writer.write_end_array();

    writer.write_property_name("meshes");
    writer.write_start_array();
    for (const MeshDef& mesh_definition : meshes_) {
        writer.write_start_object();
        writer.write_string("name", mesh_definition.name);
        writer.write_property_name("primitives");
        writer.write_start_array();
        for (const Primitive& primitive : mesh_definition.primitives) {
            writer.write_start_object();
            writer.write_property_name("attributes");
            writer.write_start_object();
            writer.write_number("POSITION", primitive.positions);
            if (primitive.uvs) {
                writer.write_number("TEXCOORD_0", *primitive.uvs);
            }
            if (primitive.joints && primitive.weights) {
                writer.write_number("JOINTS_0", *primitive.joints);
                writer.write_number("WEIGHTS_0", *primitive.weights);
            }
            writer.write_end_object();
            writer.write_number("indices", primitive.indices);
            writer.write_number("material", primitive.material);
            if (!primitive.targets.empty()) {
                writer.write_property_name("targets");
                writer.write_start_array();
                for (const int target : primitive.targets) {
                    writer.write_start_object();
                    writer.write_number("POSITION", target);
                    writer.write_end_object();
                }
                writer.write_end_array();
            }
            writer.write_end_object();
        }
        writer.write_end_array();
        if (!mesh_definition.target_names.empty()) {
            writer.write_property_name("weights");
            writer.write_start_array();
            for (std::size_t i = 0; i < mesh_definition.target_names.size();
                 ++i) {
                writer.write_number_value(0);
            }
            writer.write_end_array();
            writer.write_property_name("extras");
            writer.write_start_object();
            writer.write_property_name("targetNames");
            writer.write_start_array();
            for (const std::string& target_name :
                 mesh_definition.target_names) {
                writer.write_string_value(target_name);
            }
            writer.write_end_array();
            writer.write_end_object();
        }
        writer.write_end_object();
    }
    writer.write_end_array();

    write_objects(writer, "skins", skins_);

    if (!animations_.empty()) {
        writer.write_property_name("animations");
        writer.write_start_array();
        for (const Animation& animation : animations_) {
            writer.write_start_object();
            writer.write_string("name", animation.name);
            writer.write_property_name("samplers");
            writer.write_start_array();
            for (const Channel& channel : animation.channels) {
                writer.write_start_object();
                writer.write_number("input", channel.input);
                writer.write_number("output", channel.output);
                writer.write_string(
                    "interpolation",
                    channel.interpolation == Interpolation::Step ? "STEP"
                                                                 : "LINEAR");
                writer.write_end_object();
            }
            writer.write_end_array();
            writer.write_property_name("channels");
            writer.write_start_array();
            for (std::size_t i = 0; i < animation.channels.size(); ++i) {
                const Channel& channel = animation.channels[i];
                writer.write_start_object();
                writer.write_number("sampler", static_cast<int>(i));
                writer.write_property_name("target");
                writer.write_start_object();
                writer.write_number("node", channel.node);
                const char* path = "rotation";
                if (channel.path == ChannelPath::Weights) {
                    path = "weights";
                } else if (channel.path == ChannelPath::Translation) {
                    path = "translation";
                }
                writer.write_string("path", path);
                writer.write_end_object();
                writer.write_end_object();
            }
            writer.write_end_array();
            writer.write_end_object();
        }
        writer.write_end_array();
    }

    write_objects(writer, "materials", materials_);
    write_objects(writer, "textures", textures_);
    write_objects(writer, "images", images_);
    if (!textures_.empty()) {
        writer.write_property_name("samplers");
        writer.write_start_array();
        writer.write_start_object();
        writer.write_number("magFilter", nearest);
        writer.write_number("minFilter", nearest_mipmap_nearest);
        writer.write_number("wrapS", repeat);
        writer.write_number("wrapT", repeat);
        writer.write_end_object();
        writer.write_end_array();
    }

    write_objects(writer, "accessors", accessors_);
    write_objects(writer, "bufferViews", views_);
    if (!bin_.empty()) {
        writer.write_property_name("buffers");
        writer.write_start_array();
        writer.write_start_object();
        writer.write_number("byteLength",
                            padded(static_cast<int>(bin_.size())));
        writer.write_end_object();
        writer.write_end_array();
    }

    writer.write_end_object();
    return writer.take_text();
}

}  // namespace skynet::editor
