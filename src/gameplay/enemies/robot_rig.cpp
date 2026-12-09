#include "gameplay/enemies/robot_rig.h"

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "retroeng/core/animated_model.h"
#include "retroeng/core/math.h"
#include "formats/ais_data.h"
#include "formats/model3d.h"
#include "gameplay/enemies/enemy_models.h"
#include "gameplay/enemies/enemy_part.h"
#include "gameplay/enemies/robot_anims.h"
#include "assets/mods/robot_replacement.h"

namespace skynet::enemies {
namespace {

using retroeng::AnimatedModelBuilder;
using retroeng::AnimatedPart;
using retroeng::AnimatedShape;
using retroeng::GltfAlphaMode;
using retroeng::GltfMaterial;
using retroeng::Mat4;
using retroeng::Quat;
using retroeng::Trs;
using retroeng::Vec2;
using retroeng::Vec3;
using retroeng::Vec4;
using retroeng::render::Vertex;

/// A segment's turn as DOS places it: Ry(yaw)*Rx(pitch)*Rz(-roll), for row
/// vectors.
Quat turn_of(float yaw, float pitch, float roll) {
    return retroeng::quat_from_rotation_matrix(
        Mat4::create_rotation_y(yaw) * Mat4::create_rotation_x(pitch) *
        Mat4::create_rotation_z(-roll));
}

std::vector<RobotRig::Segment> place(const std::vector<RigSegment>& segments) {
    std::vector<RobotRig::Segment> placed;
    placed.reserve(segments.size());
    for (const RigSegment& segment : segments) {
        placed.push_back(
            RobotRig::Segment{segment.offset,
                              turn_of(segment.rest_yaw, segment.rest_pitch,
                                      segment.roll)});
    }
    return placed;
}

/// The index of `segment`'s parent among the earlier segments, by reference;
/// -1: none.
int parent_of(const std::vector<EnemyPart*>& segments, int index) {
    for (int p = 0; p < index; ++p) {
        if (segments[static_cast<std::size_t>(p)] ==
            segments[static_cast<std::size_t>(index)]->parent) {
            return p;
        }
    }
    return -1;
}

/// One frame of a surface as an AnimatedShape: positions, unpacked normals and
/// texture coordinates. The normals unpacked: packed again by the mesh, as a
/// static batch packs them again when it places them.
AnimatedShape shape_of(const ModelSurface& surface) {
    AnimatedShape shape;
    shape.positions.reserve(surface.vertices.size());
    std::vector<Vec3> normals;
    normals.reserve(surface.vertices.size());
    std::vector<Vec2> uvs;
    uvs.reserve(surface.vertices.size());
    for (const Vertex& vertex : surface.vertices) {
        shape.positions.push_back(vertex.position);
        normals.push_back(Vertex::unpack_normal(vertex.normal));
        uvs.push_back(vertex.uv);
    }
    shape.normals = std::move(normals);
    shape.uvs = std::move(uvs);
    return shape;
}

/// One model material per surface key, shared by every segment drawing it.
int material_index(
    AnimatedModelBuilder& builder,
    std::vector<std::pair<SurfaceKey, std::optional<GpuTexture>>>& surfaces,
    std::map<SurfaceKey, int>& materials, const ModelSurface& surface) {
    const auto known = materials.find(surface.key);
    if (known != materials.end()) {
        return known->second;
    }

    GltfMaterial material;
    material.name = surface.key.texture.is_none()
                        ? "palette " +
                              std::to_string(surface.key.flat_index)
                        : "texture " +
                              std::to_string(surface.key.texture.index);
    material.base_colour = Vec4{1.0f, 1.0f, 1.0f, 1.0f};
    material.alpha_mode = GltfAlphaMode::Opaque;
    material.alpha_cutoff = 0.5f;
    material.double_sided = false;

    const int index = builder.add_material(std::move(material));
    materials.emplace(surface.key, index);
    surfaces.emplace_back(surface.key, surface.texture);
    return index;
}

/// A model's rigid parts on `node`: per texture word (frame 0's surfaces),
/// every frame's positions, normals and texture coordinates as its shapes.
std::vector<AnimatedPart> parts_of(
    const EnemyModelInfo& model, TextureStore& textures, int node,
    const std::function<int(const ModelSurface&)>& material) {
    const int frame_count = std::max(model.frames, 1);
    std::vector<std::vector<ModelSurface>> frames;
    frames.reserve(static_cast<std::size_t>(frame_count));
    for (int frame = 0; frame < frame_count; ++frame) {
        frames.push_back(ModelMesh::surfaces(*model.model, textures, frame,
                                             /*smooth=*/true));
    }

    std::vector<AnimatedPart> parts;
    if (frames.empty()) {
        return parts;
    }

    const std::size_t surface_count = frames[0].size();
    for (std::size_t s = 0; s < surface_count; ++s) {
        const ModelSurface& first = frames[0][s];
        std::vector<AnimatedShape> shapes;
        shapes.reserve(frames.size());
        for (const std::vector<ModelSurface>& frame : frames) {
            shapes.push_back(shape_of(frame[s]));
        }

        AnimatedPart part;
        part.name = model.file;
        part.material = material(first);
        part.indices = first.indices;
        part.uvs = shapes[0].uvs;
        part.shapes = std::move(shapes);
        part.node = node;
        parts.push_back(std::move(part));
    }
    return parts;
}

bool starts_with(const std::string& text, const std::string& start) {
    return text.size() >= start.size() &&
           text.compare(0, start.size(), start) == 0;
}

// ---- RobotClips (SkyNet.Game/Enemies/RobotClips.cs): which clip of a whole-
// robot model plays for an AIS block. Exact name, then a loose key (case, an
// exporter's "object|" prefix and the separators ' ' _ - . ignored), then the
// role of a numbered block ("fire 2" -> "fire").

const retroeng::AnimatedClip* match_clip(
    const retroeng::AnimatedModel& model, const std::string& anim) {
    const std::vector<retroeng::AnimatedClip>& clips = model.clips();
    std::vector<std::string> names;
    names.reserve(clips.size());
    for (const retroeng::AnimatedClip& clip : clips) {
        names.push_back(clip.name);
    }

    const int index = RobotClips::match(anim, names);
    return index >= 0 ? &clips[static_cast<std::size_t>(index)] : nullptr;
}

}  // namespace

int RobotClips::match(std::string_view anim,
                      const std::vector<std::string>& clips) {
    for (std::size_t i = 0; i < clips.size(); ++i) {
        if (std::string_view(clips[i]) == anim) {
            return static_cast<int>(i);
        }
    }

    const std::string anim_key = key(anim);
    for (std::size_t i = 0; i < clips.size(); ++i) {
        if (key(clips[i]) == anim_key) {
            return static_cast<int>(i);
        }
    }

    const std::optional<std::string> clip_role = role(anim);
    if (!clip_role) {
        return -1;
    }
    const std::string role_key = key(*clip_role);
    for (std::size_t i = 0; i < clips.size(); ++i) {
        if (key(clips[i]) == role_key) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

std::string RobotClips::key(std::string_view name) {
    const std::size_t bar = name.rfind('|');
    const std::string_view rest =
        bar == std::string_view::npos ? name : name.substr(bar + 1);
    std::string key;
    key.reserve(rest.size());
    for (const char c : rest) {
        if (c == ' ' || c == '_' || c == '-' || c == '.') {
            continue;
        }
        key.push_back(static_cast<char>(
            std::tolower(static_cast<unsigned char>(c))));
    }
    return key;
}

std::optional<std::string> RobotClips::role(std::string_view anim) {
    const std::size_t space = anim.rfind(' ');
    if (space == std::string_view::npos || space == 0) {
        return std::nullopt;
    }
    const std::string_view number = anim.substr(space + 1);
    if (number.empty()) {
        return std::nullopt;
    }
    for (const char c : number) {
        if (!std::isdigit(static_cast<unsigned char>(c))) {
            return std::nullopt;
        }
    }
    return std::string(anim.substr(0, space));
}

RobotRig::RobotRig(RigSource source, std::vector<int> node_segment)
    : source_(source), node_segment_(std::move(node_segment)) {}

std::string RobotRig::joint_prefix(int index) {
    return "seg" + std::to_string(index) + "_";
}

std::string RobotRig::joint_name(int index, const std::string& model) {
    std::string upper = model;
    for (char& c : upper) {
        c = static_cast<char>(
            std::toupper(static_cast<unsigned char>(c)));
    }
    return joint_prefix(index) + upper;
}

void RigSegment::copy(const std::vector<EnemyPart*>& segments,
                      std::vector<RigSegment>& out,
                      const retroeng::PhaseClock* session) {
    out.clear();
    for (std::size_t i = 0; i < segments.size(); ++i) {
        const EnemyPart& part = *segments[i];
        out.push_back(RigSegment{{part.type, session},
                                 {part.model, session},
                                 parent_of(segments, static_cast<int>(i)),
                                 part.offset, part.rest_yaw, part.rest_pitch,
                                 part.roll});
    }
}

std::unique_ptr<RobotRig> RobotRig::dos(
    const std::vector<RigSegment>& segments, TextureStore& textures) {
    AnimatedModelBuilder builder;
    std::vector<std::pair<SurfaceKey, std::optional<GpuTexture>>> surfaces;
    std::map<SurfaceKey, int> materials;
    std::vector<int> part_segments;
    std::vector<int> node_segment;

    const std::vector<Segment> placed = place(segments);
    for (std::size_t i = 0; i < segments.size(); ++i) {
        const Segment& segment = placed[i];
        const int index = static_cast<int>(i);
        const int node = builder.add_node(
            i == 0 ? std::string("root")
                   : "segment " + std::to_string(i),
            segments[i].parent,
            i == 0 ? Trs::identity()
                   : Trs{segment.offset, segment.rest, Vec3{1.0f, 1.0f, 1.0f}});
        node_segment.push_back(index);

        const EnemyModelInfo* model = segments[i].model.get();
        if (model == nullptr) {
            continue;
        }

        const auto material = [&builder, &surfaces, &materials](
                                  const ModelSurface& surface) {
            return material_index(builder, surfaces, materials, surface);
        };
        for (AnimatedPart part :
             parts_of(*model, textures, node, material)) {
            builder.add_part(std::move(part));
            part_segments.push_back(index);
        }
    }

    auto rig = std::unique_ptr<RobotRig>(new RobotRig(RigSource::Dos,
                                                      std::move(node_segment)));
    rig->owned_.emplace(builder.build());
    rig->model_ = &*rig->owned_;
    rig->segments_ = placed;
    rig->surfaces_ = std::move(surfaces);
    rig->part_segments_ = std::move(part_segments);
    return rig;
}

std::unique_ptr<RobotRig> RobotRig::mod(
    const std::vector<RigSegment>& segments,
    std::shared_ptr<const mods::RobotReplacement> replacement,
    const formats::AisData* ais) {
    const retroeng::AnimatedModel& model = replacement->model();

    std::vector<int> node_segment(model.nodes().size(), -1);
    for (std::size_t n = 0; n < model.nodes().size(); ++n) {
        for (std::size_t i = 1; i < segments.size(); ++i) {
            if (starts_with(model.nodes()[n].name,
                            joint_prefix(static_cast<int>(i)))) {
                node_segment[n] = static_cast<int>(i);
            }
        }
    }

    auto rig = std::unique_ptr<RobotRig>(new RobotRig(
        RigSource::Mod, std::move(node_segment)));
    rig->replacement_ = std::move(replacement);
    rig->model_ = &rig->replacement_->model();
    rig->segments_ = place(segments);
    if (ais == nullptr || segments.empty()) {
        return rig;
    }

    for (const RobotAnim& anim : RobotAnims::of(*ais, segments[0].type.get())) {
        if (const retroeng::AnimatedClip* clip = match_clip(model, anim.name)) {
            const retroeng::ClipLoop loop =
                (anim.block.flags & formats::AisAnimBlock::loop) != 0
                    ? retroeng::ClipLoop::Repeat
                    : retroeng::ClipLoop::Once;
            rig->clips_[anim.block.va] = {clip, loop};
        }
    }

    return rig;
}

}  // namespace skynet::enemies
