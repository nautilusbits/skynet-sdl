#include "editor/gltf_export.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "retroeng/core/log.h"
#include "retroeng/core/png_writer.h"
#include "data/game_tables.h"
#include "formats/bsa.h"
#include "formats/map_file.h"
#include "gameplay/enemies/robot_anims.h"
#include "gameplay/enemies/robot_rig.h"
#include "editor/glb_writer.h"

namespace skynet::editor {
namespace {

using formats::EnemySegment;
using formats::EnemyType;
using formats::Model3D;
using formats::ModelFace;
using formats::ModelVertex;
using retroeng::Mat4;
using retroeng::Quat;
using retroeng::Vec2;
using retroeng::Vec3;
using retroeng::Vec4;

/// How a texture word is drawn: a flat palette colour or a TEXTURE.NNN image.
enum class Texturing { Flat, Image };

/// A texture word's material and, when textured, the image's size (its UVs'
/// scale).
struct Surface {
    int material = 0;
    Texturing textured = Texturing::Flat;
    int width = 0;
    int height = 0;
};

/// A skinned primitive's joint, the joint's rest placement and the mesh's
/// morph target count.
struct Skinning {
    int joint = 0;
    Mat4 world;
    int targets = 0;
};

Vec3 to_vec(const formats::Vec3f& value) {
    return Vec3{value.x, value.y, value.z};
}

std::string lower_ascii(std::string text) {
    for (char& c : text) {
        if (c >= 'A' && c <= 'Z') {
            c = static_cast<char>(c - 'A' + 'a');
        }
    }
    return text;
}

bool equals_ignore_case(std::string_view a, std::string_view b) {
    if (a.size() != b.size()) {
        return false;
    }
    for (std::size_t i = 0; i < a.size(); ++i) {
        char left = a[i];
        char right = b[i];
        if (left >= 'A' && left <= 'Z') {
            left = static_cast<char>(left - 'A' + 'a');
        }
        if (right >= 'A' && right <= 'Z') {
            right = static_cast<char>(right - 'A' + 'a');
        }
        if (left != right) {
            return false;
        }
    }
    return true;
}

bool ends_with_ignore_case(std::string_view text, std::string_view suffix) {
    return text.size() >= suffix.size() &&
           equals_ignore_case(text.substr(text.size() - suffix.size()), suffix);
}

/// The model's name without the .3D extension ("BOX.3D" -> "BOX").
std::string model_name_of(const std::string& file) {
    return ends_with_ignore_case(file, ".3D")
               ? file.substr(0, file.size() - 3)
               : file;
}

/// A number as the C# "D3" format writes it ("007").
std::string padded3(int value) {
    std::string text = std::to_string(value);
    while (text.size() < 3) {
        text.insert(text.begin(), '0');
    }
    return text;
}

std::string join(const std::vector<std::string>& parts,
                 const std::string& separator) {
    std::string text;
    for (std::size_t i = 0; i < parts.size(); ++i) {
        if (i > 0) {
            text += separator;
        }
        text += parts[i];
    }
    return text;
}

void write_file(const std::string& path,
                const std::vector<std::uint8_t>& bytes) {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out) {
        throw std::runtime_error("cannot write " + path);
    }
    if (!bytes.empty()) {
        out.write(reinterpret_cast<const char*>(bytes.data()),
                  static_cast<std::streamsize>(bytes.size()));
    }
    if (!out) {
        throw std::runtime_error("cannot write " + path);
    }
}

/// The .3D names of both model archives, each archive's names in ordinal
/// order, the first spelling of a doubled name winning (GameAssets.Models).
std::vector<std::string> model_names(const formats::GameData& data) {
    const char* archives[] = {"MDMDOBJS.BSA", "MDMDENMS.BSA"};
    std::vector<std::string> names;
    std::set<std::string> seen;
    for (const char* archive : archives) {
        if (!data.exists(archive)) {
            continue;
        }
        const std::unique_ptr<formats::BsaArchive> opened =
            data.open_archive(archive);
        if (!opened) {
            continue;
        }

        std::vector<const formats::BsaEntry*> entries;
        for (const formats::BsaEntry& entry : opened->entries()) {
            if (ends_with_ignore_case(entry.name, ".3D")) {
                entries.push_back(&entry);
            }
        }
        std::sort(entries.begin(), entries.end(),
                  [](const formats::BsaEntry* a, const formats::BsaEntry* b) {
                      return a->name < b->name;
                  });
        for (const formats::BsaEntry* entry : entries) {
            const std::string name =
                entry->name.substr(0, entry->name.size() - 3);
            if (seen.insert(lower_ascii(name)).second) {
                names.push_back(name);
            }
        }
    }
    return names;
}

}  // namespace

/// A robot segment as a skin joint: name, model, parent joint (-1: none),
/// rest pose and its placement in the robot.
struct GltfExport::Joint {
    std::string name;
    std::optional<formats::Model3D> model;
    int parent = -1;
    Vec3 offset;
    Quat turn;
    Mat4 world;
};

/// One file's build: its writer, materials by texture word and meshes by
/// model name.
class GltfExport::Job {
public:
    Job(GltfExport& owner, GlbWriter glb)
        : owner_(owner), glb_(std::move(glb)) {}

    GlbWriter& glb() { return glb_; }

    /// The model's mesh (made once per file): a primitive per texture word, a
    /// morph target per extra frame.
    int mesh(const std::string& name, const Model3D& model) {
        const std::string key = lower_ascii(name);
        const auto known = meshes_.find(key);
        if (known != meshes_.end()) {
            return known->second;
        }

        std::vector<GlbWriter::Primitive> primitives;
        for (const auto& group : groups_of(model)) {
            primitives.push_back(
                primitive(model, group.second, material(group.first)));
        }

        std::vector<std::string> targets;
        for (std::size_t k = 1; k < model.frames().size(); ++k) {
            targets.push_back("frame " + std::to_string(k));
        }
        const int index =
            glb_.mesh(name, std::move(primitives), std::move(targets));
        meshes_[key] = index;
        return index;
    }

    /// The robot as one skinned mesh on a skeleton of its segments, with a
    /// clip per AIS block.
    void rig(const std::string& name, const Model3D& model,
             const EnemyType& robot) {
        const std::vector<Joint> segments = owner_.joints(robot, name, model);
        std::vector<int> nodes(segments.size(), 0);
        for (std::size_t i = 0; i < segments.size(); ++i) {
            const Joint& joint = segments[i];
            nodes[i] = glb_.node(
                joint.name, std::nullopt,
                joint.parent >= 0
                    ? std::optional<int>(nodes[static_cast<std::size_t>(
                          joint.parent)])
                    : std::nullopt,
                joint.offset, joint.turn);
        }

        // A vertex goes from the robot's space into its joint's: the inverse
        // of the joint's rest placement.
        std::vector<Mat4> binds;
        binds.reserve(segments.size());
        for (const Joint& joint : segments) {
            Mat4 inverse;
            binds.push_back(joint.world.try_invert(inverse) ? inverse
                                                            : Mat4::identity());
        }
        const int skin = glb_.skin(name, nodes, glb_.mat4s(binds));

        // Every segment's faces, placed at rest; the root's frames are the
        // mesh's morph targets.
        const int target_count = static_cast<int>(model.frames().size()) - 1;
        std::vector<GlbWriter::Primitive> primitives;
        for (std::size_t i = 0; i < segments.size(); ++i) {
            if (!segments[i].model) {
                continue;
            }
            const Model3D& segment_model = *segments[i].model;
            for (const auto& group : groups_of(segment_model)) {
                primitives.push_back(primitive(
                    segment_model, group.second, material(group.first),
                    Skinning{static_cast<int>(i), segments[i].world,
                             target_count}));
            }
        }

        std::vector<std::string> target_names;
        for (int k = 1; k <= target_count; ++k) {
            target_names.push_back("frame " + std::to_string(k));
        }
        const int mesh =
            glb_.mesh(name, std::move(primitives), std::move(target_names));
        const int body = glb_.node(name, mesh, std::nullopt, Vec3{},
                                   std::nullopt, skin);
        clips(robot, model, body, nodes, segments);
    }

    /// The model's frames as one Step channel of morph weights: at frame k,
    /// target k-1 is 1.
    void animate(int node, const Model3D& model) {
        const int frames = static_cast<int>(model.frames().size());
        if (frames < 2) {
            return;
        }

        int times = 0;
        const auto known = times_.find(frames);
        if (known != times_.end()) {
            times = known->second;
        } else {
            std::vector<float> values;
            values.reserve(static_cast<std::size_t>(frames));
            for (int k = 0; k < frames; ++k) {
                values.push_back(static_cast<float>(k) / frames_per_second);
            }
            times = glb_.scalars(values, GlbWriter::Bounds::MinMax);
            times_[frames] = times;
        }

        const int targets = frames - 1;
        std::vector<float> weights(
            static_cast<std::size_t>(frames) * static_cast<std::size_t>(targets),
            0.0f);
        for (int k = 1; k < frames; ++k) {
            weights[static_cast<std::size_t>(k) *
                        static_cast<std::size_t>(targets) +
                    static_cast<std::size_t>(k - 1)] = 1.0f;
        }

        glb_.animate(animation_name, node, GlbWriter::ChannelPath::Weights,
                     times, glb_.scalars(weights, GlbWriter::Bounds::None),
                     GlbWriter::Interpolation::Step);
    }

private:
    /// The faces grouped by texture word, in ascending word order (the C#
    /// GroupBy/OrderBy).
    static std::map<std::uint16_t, std::vector<const ModelFace*>> groups_of(
        const Model3D& model) {
        std::map<std::uint16_t, std::vector<const ModelFace*>> groups;
        for (const ModelFace& face : model.faces()) {
            groups[face.texture].push_back(&face);
        }
        return groups;
    }

    // A clip per AIS block the robot's script starts; without one, every
    // frame in order (as NAME.glb).
    void clips(const EnemyType& robot, const Model3D& model, int body,
               const std::vector<int>& nodes,
               const std::vector<Joint>& segments) {
        const int frames = static_cast<int>(model.frames().size());
        std::vector<enemies::RobotAnim> anims;
        if (owner_.ais_ != nullptr) {
            anims = enemies::RobotAnims::of(*owner_.ais_, &robot);
        }
        if (anims.empty() && frames > 1) {
            std::vector<int> every_frame;
            every_frame.reserve(static_cast<std::size_t>(frames));
            for (int k = 0; k < frames; ++k) {
                every_frame.push_back(k);
            }
            clip(animation_name, every_frame, frames_per_second, frames - 1,
                 body, nodes, segments);
            return;
        }

        for (const enemies::RobotAnim& animation : anims) {
            std::vector<int> shown;
            shown.reserve(animation.block.frames.size());
            for (const formats::AisAnimFrame& frame :
                 animation.block.frames) {
                shown.push_back(std::min(static_cast<int>(frame.frame),
                                         frames - 1));
            }
            clip(animation.name, shown,
                 animation.block.fps() > 0
                     ? static_cast<float>(animation.block.fps())
                     : frames_per_second,
                 frames - 1, body, nodes, segments);
        }
    }

    /// Clip `clip`: the root shows frame shown[k] from k / fps s (Step morph
    /// weights, the last held to the end, so the clip lasts shown.Length /
    /// fps); every joint keyed at its rest pose.
    void clip(const std::string& clip, const std::vector<int>& shown, float fps,
              int targets, int body, const std::vector<int>& nodes,
              const std::vector<Joint>& segments) {
        if (shown.empty()) {
            return;
        }

        const float end =
            static_cast<float>(shown.size()) / fps;
        if (targets > 0) {
            const std::size_t keys = shown.size() + 1;
            std::vector<float> weights(
                keys * static_cast<std::size_t>(targets), 0.0f);
            for (std::size_t k = 0; k < keys; ++k) {
                const int frame =
                    shown[std::min(k, shown.size() - 1)];
                if (frame > 0) {
                    weights[k * static_cast<std::size_t>(targets) +
                            static_cast<std::size_t>(frame - 1)] = 1.0f;
                }
            }

            std::vector<float> times;
            times.reserve(keys);
            for (std::size_t k = 0; k < keys; ++k) {
                times.push_back(static_cast<float>(k) / fps);
            }
            const int times_accessor =
                glb_.scalars(times, GlbWriter::Bounds::MinMax);
            glb_.animate(clip, body, GlbWriter::ChannelPath::Weights,
                         times_accessor,
                         glb_.scalars(weights, GlbWriter::Bounds::None),
                         GlbWriter::Interpolation::Step);
        }

        // DOS moves no segment in a block (turrets aim at run time): the rest
        // pose, a track for the modder to key.
        const std::vector<float> span = {0.0f, end};
        const int span_accessor = glb_.scalars(span, GlbWriter::Bounds::MinMax);
        for (std::size_t i = 0; i < segments.size(); ++i) {
            const Vec3 offset = segments[i].offset;
            const Quat turn = segments[i].turn;
            const std::vector<Vec3> offsets = {offset, offset};
            glb_.animate(clip, nodes[i],
                         GlbWriter::ChannelPath::Translation, span_accessor,
                         glb_.vec3s(offsets, GlbWriter::ViewTarget::None),
                         GlbWriter::Interpolation::Linear);
            const Vec4 rotation{turn.x, turn.y, turn.z, turn.w};
            const std::vector<Vec4> rotations = {rotation, rotation};
            glb_.animate(clip, nodes[i], GlbWriter::ChannelPath::Rotation,
                         span_accessor,
                         glb_.vec4s(rotations, GlbWriter::ViewTarget::None),
                         GlbWriter::Interpolation::Linear);
        }
    }

    // The faces' corners unwelded (each face its own UVs), frame 0 as the
    // base, later frames as deltas. Skinned: placed at the segment's rest,
    // bound to its joint alone; a segment other than the root gets zero
    // targets.
    GlbWriter::Primitive primitive(
        const Model3D& model, const std::vector<const ModelFace*>& faces,
        const Surface& surface,
        std::optional<Skinning> skinning = std::nullopt) {
        std::vector<int> corners;
        for (const ModelFace* face : faces) {
            corners.insert(corners.end(), face->indices.begin(),
                           face->indices.end());
        }

        std::vector<std::uint32_t> indices;
        std::uint32_t at = 0;
        for (const ModelFace* face : faces) {
            for (const std::array<int, 3>& triangle :
                 Model3D::triangle_fan(*face)) {
                indices.push_back(at +
                                  static_cast<std::uint32_t>(triangle[0]));
                indices.push_back(at +
                                  static_cast<std::uint32_t>(triangle[1]));
                indices.push_back(at +
                                  static_cast<std::uint32_t>(triangle[2]));
            }
            at += static_cast<std::uint32_t>(face->vertex_count());
        }

        const std::optional<Mat4> world =
            skinning ? std::optional<Mat4>(skinning->world) : std::nullopt;
        const std::vector<Vec3> frame0 =
            positions(model.frames()[0], corners, world);
        std::vector<int> targets;
        if (!skinning || skinning->joint <= 0) {
            targets = deltas(model, corners, frame0, world);
        } else if (skinning->targets > 0) {
            const int zeros = glb_.zeros3(static_cast<int>(frame0.size()));
            targets.assign(static_cast<std::size_t>(skinning->targets), zeros);
        }

        // A flat colour has no texture to map: no UVs (they would be unused).
        std::optional<int> uvs;
        if (surface.textured == Texturing::Image) {
            std::vector<Vec2> coordinates;
            for (const ModelFace* face : faces) {
                for (const formats::Vec2f& uv :
                     model.face_uvs(*face, surface.width, surface.height)) {
                    coordinates.push_back(Vec2{uv.x, uv.y});
                }
            }
            uvs = glb_.vec2s(coordinates);
        }
        const int position_accessor = glb_.vec3s(frame0);
        const int index_accessor = glb_.indices(indices);
        if (!skinning) {
            return GlbWriter::Primitive{position_accessor, uvs,
                                        index_accessor, surface.material,
                                        targets};
        }

        std::vector<std::uint16_t> joints(frame0.size() * 4, 0);
        for (std::size_t i = 0; i < frame0.size(); ++i) {
            joints[i * 4] = static_cast<std::uint16_t>(skinning->joint);
        }
        // The C# writer makes the weights accessor before the joints one.
        const std::vector<Vec4> weights(frame0.size(), Vec4::unit_x());
        const int weight_accessor =
            glb_.vec4s(weights, GlbWriter::ViewTarget::Vertices);
        return GlbWriter::Primitive{position_accessor, uvs, index_accessor,
                                    surface.material,    targets,
                                    glb_.joints4(joints), weight_accessor};
    }

    // Frames 1..N-1 as morph targets: each frame's move from frame 0.
    std::vector<int> deltas(const Model3D& model,
                            const std::vector<int>& corners,
                            const std::vector<Vec3>& frame0,
                            const std::optional<Mat4>& world) {
        std::vector<int> targets;
        for (std::size_t k = 1; k < model.frames().size(); ++k) {
            std::vector<Vec3> frame =
                positions(model.frames()[k], corners, world);
            for (std::size_t i = 0; i < frame.size(); ++i) {
                frame[i] -= frame0[i];
            }
            targets.push_back(glb_.vec3s(frame));
        }
        return targets;
    }

    static std::vector<Vec3> positions(const std::vector<ModelVertex>& vertices,
                                       const std::vector<int>& corners,
                                       const std::optional<Mat4>& world) {
        std::vector<Vec3> out;
        out.reserve(corners.size());
        for (const int index : corners) {
            Vec3 position = to_vec(
                Model3D::to_y_up(vertices.at(static_cast<std::size_t>(index))));
            if (world) {
                position = retroeng::transform(position, *world);
            }
            out.push_back(position);
        }
        return out;
    }

    /// A texture word's material, as ModelMesh.Surfaces draws it: words <=
    /// 0xFF a flat palette colour, others the TEXTURE.<bank> record (missing:
    /// the haze colour).
    Surface material(int word) {
        const auto known = materials_.find(word);
        if (known != materials_.end()) {
            return known->second;
        }

        const int bank = word >> 7;
        const int record = word & 0x7F;
        const formats::TextureRecord* texture =
            owner_.textures_.record(bank, record);
        Surface made;
        if (word <= 0xFF || texture == nullptr) {
            const int colour =
                word <= 0xFF && texture != nullptr && !texture->pixels.empty()
                    ? texture->pixels[0]
                    : formats::HazeTable::haze_index;
            const std::string name =
                word <= 0xFF
                    ? "palette " + padded3(word)
                    : "TEXTURE." + padded3(bank) + " #" + padded3(record) +
                          " (missing)";
            made.material =
                glb_.material(name, owner_.linear(colour), std::nullopt);
            made.textured = Texturing::Flat;
        } else {
            made.material = glb_.material(
                "TEXTURE." + padded3(bank) + " #" + padded3(record),
                Vec4::one(), owner_.png(*texture));
            made.textured = Texturing::Image;
            made.width = texture->width;
            made.height = texture->height;
        }
        materials_[word] = made;
        return made;
    }

    GltfExport& owner_;
    GlbWriter glb_;
    std::map<int, Surface> materials_;
    std::map<std::string, int> meshes_;
    std::map<int, int> times_;
};

GltfExport::GltfExport(const formats::GameData& data,
                       const formats::AisData* ais)
    : data_(data), ais_(ais), textures_(nullptr, data) {}

formats::Palette& GltfExport::palette() {
    if (!palette_) {
        std::optional<formats::Palette> loaded = data_.load_palette();
        if (!loaded) {
            throw std::runtime_error("no game palette");
        }
        palette_ = std::move(*loaded);
    }
    return *palette_;
}

std::string GltfExport::file_name(const std::string& name,
                                  RobotSegments segments) {
    return name +
           (segments == RobotSegments::With ? robot_suffix : "") + extension;
}

std::optional<formats::EnemyType> GltfExport::robot(
    const std::string& name) const {
    if (ais_ == nullptr) {
        return std::nullopt;
    }
    for (const EnemyType& type : ais_->types()) {
        if (!type.segments.empty() &&
            equals_ignore_case(model_name_of(type.model_file), name)) {
            return type;
        }
    }
    return std::nullopt;
}

std::vector<std::string> GltfExport::write(const std::string& name,
                                           const std::string& dir) {
    std::vector<std::string> written;
    std::filesystem::create_directories(std::filesystem::path(dir));
    std::vector<RobotSegments> variants = {RobotSegments::Without};
    if (robot(name)) {
        variants.push_back(RobotSegments::With);
    }
    for (const RobotSegments segments : variants) {
        std::optional<std::vector<std::uint8_t>> glb = to_glb(name, segments);
        if (!glb) {
            continue;
        }
        const std::string path =
            (std::filesystem::path(dir) / file_name(name, segments)).string();
        write_file(path, *glb);
        written.push_back(path);
    }
    return written;
}

std::optional<std::vector<std::uint8_t>> GltfExport::to_glb(
    const std::string& name, RobotSegments segments) {
    std::optional<formats::Model3D> model = data_.load_model(name + ".3D");
    if (!model) {
        return std::nullopt;
    }

    Job job(*this, GlbWriter{});
    if (segments == RobotSegments::With) {
        std::optional<formats::EnemyType> segment_robot = robot(name);
        if (segment_robot) {
            job.rig(name, *model, *segment_robot);
            return job.glb().build();
        }
    }

    const int root = job.glb().node(name, job.mesh(name, *model));
    job.animate(root, *model);
    return job.glb().build();
}

std::optional<std::vector<std::uint8_t>> GltfExport::to_glb(
    const EnemyType& robot) {
    const std::string name = model_name_of(robot.model_file);
    std::optional<formats::Model3D> model = data_.load_model(robot.model_file);
    if (!model) {
        return std::nullopt;
    }

    Job job(*this, GlbWriter{});
    job.rig(name, *model, robot);
    return job.glb().build();
}

std::string GltfExport::joint_name(int index, const std::string& model) {
    return enemies::RobotRig::joint_name(index, model);
}

std::vector<GltfExport::Joint> GltfExport::joints(
    const EnemyType& robot_type, const std::string& name,
    const Model3D& model) {
    std::vector<Joint> list;
    list.push_back(Joint{joint_name(0, name), model, -1, Vec3{},
                         Quat::identity(), Mat4::identity()});
    add_joints(robot_type, 0, 0, list);
    return list;
}

void GltfExport::add_joints(const EnemyType& type, int parent, int depth,
                            std::vector<Joint>& joints) {
    if (depth >= max_segment_depth || ais_ == nullptr) {
        return;
    }

    for (const EnemySegment& segment : type.segments) {
        if (segment.child_type < 0 ||
            segment.child_type >= static_cast<int>(ais_->types().size())) {
            continue;
        }

        const EnemyType& child =
            ais_->types()[static_cast<std::size_t>(segment.child_type)];
        const Mat4 turn =
            Mat4::create_rotation_y(static_cast<float>(
                formats::MapFile::angle_radians(segment.yaw))) *
            Mat4::create_rotation_x(static_cast<float>(
                formats::MapFile::angle_radians(segment.pitch))) *
            Mat4::create_rotation_z(static_cast<float>(
                -formats::MapFile::angle_radians(segment.roll)));
        const Vec3 offset{static_cast<float>(segment.x),
                          static_cast<float>(-segment.y),
                          static_cast<float>(-segment.z)};
        const Mat4 world = turn * Mat4::create_translation(offset) *
                           joints[static_cast<std::size_t>(parent)].world;
        const std::string model_name =
            child.model_file.size() > 0 ? model_name_of(child.model_file)
                                        : child.name;
        std::optional<formats::Model3D> child_model;
        if (!child.model_file.empty()) {
            child_model = data_.load_model(child.model_file);
        }
        joints.push_back(Joint{
            joint_name(static_cast<int>(joints.size()), model_name),
            std::move(child_model), parent, offset,
            retroeng::quat_from_rotation_matrix(turn), world});
        add_joints(child, static_cast<int>(joints.size()) - 1, depth + 1,
                   joints);
    }
}

std::vector<std::uint8_t> GltfExport::png(
    const formats::TextureRecord& record) {
    const formats::Palette& game_palette = palette();
    const std::vector<std::uint8_t>& rgb = game_palette.rgb();
    const std::size_t pixels =
        static_cast<std::size_t>(record.width) *
        static_cast<std::size_t>(record.height);
    std::vector<std::uint8_t> rgba(pixels * 4, 0);
    const std::size_t count = std::min(pixels, record.pixels.size());
    for (std::size_t i = 0; i < count; ++i) {
        const int index = record.pixels[i];
        const int colour =
            index == 0 ? formats::HazeTable::haze_index : index;
        rgba[i * 4] = rgb[static_cast<std::size_t>(colour) * 3];
        rgba[i * 4 + 1] = rgb[static_cast<std::size_t>(colour) * 3 + 1];
        rgba[i * 4 + 2] = rgb[static_cast<std::size_t>(colour) * 3 + 2];
        rgba[i * 4 + 3] = index == 0 ? 0 : 255;
    }

    return retroeng::encode_png(record.width, record.height,
                                retroeng::PngChannels::Rgba, rgba.data(),
                                rgba.size(), retroeng::DeflateLevel::Optimal,
                                std::nullopt, nullptr);
}

retroeng::Vec4 GltfExport::linear(int index) {
    const formats::Palette& game_palette = palette();
    const auto to_linear = [](std::uint8_t c) {
        const float value = static_cast<float>(c) / 255.0f;
        return value <= 0.04045f
                   ? value / 12.92f
                   : std::pow((value + 0.055f) / 1.055f, 2.4f);
    };
    return Vec4{to_linear(game_palette.r(index)),
                to_linear(game_palette.g(index)),
                to_linear(game_palette.b(index)), 1.0f};
}

int GltfExport::run(const formats::GameData& data, const std::string& which,
                    const std::string& dir) {
    const std::shared_ptr<const formats::AisData> ais = data::GameTables::ais();
    GltfExport exporter(data, ais.get());
    const bool every = equals_ignore_case(which, all);

    // Both archives may hold a name: the game loads one, so it is written
    // once.
    std::vector<std::string> names;
    if (every) {
        names = model_names(data);
    } else {
        names.push_back(which);
    }

    int failed = 0;
    for (const std::string& name : names) {
        const std::vector<std::string> written = exporter.write(name, dir);
        if (!written.empty()) {
            retroeng::Log::info("Export", join(written, ", "));
            continue;
        }

        // A few archive models do not parse for the game either (all:
        // skipped; one asked for: an error).
        ++failed;
        if (every) {
            retroeng::Log::warn(
                "Export", name + ".3D: does not load, skipped");
            continue;
        }

        retroeng::Log::error("Export",
                             name + ".3D: not found or does not load");
    }

    const std::string total =
        std::to_string(static_cast<int>(names.size()) - failed) + " of " +
        std::to_string(names.size()) + " model(s) written to " +
        std::filesystem::absolute(std::filesystem::path(dir)).string();
    retroeng::Log::info("Export", total);
    return failed == 0 || every ? 0 : 1;
}

}  // namespace skynet::editor
