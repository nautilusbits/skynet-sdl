#pragma once

// Port of SkyNet.Game/Enemies/RobotRig.cs: a robot type's look as one
// AnimatedModel, shared by every robot of that type (each poses its own
// RobotPose). Hit spheres, feet, AI and timings never read it.
//
//   DOS: segment i (depth first, root 0) -> node i: rest = offset + rest turn
//        (Enemy.AddSegments)
//        -> a rigid part per texture word -> shapes = the .3D frames (positions,
//           normals, texture coordinates per frame: a frame may remap a quad's
//           fourth corner)
//        the AIS script picks each segment's frame (Reshape); a segment's
//        placement now (a turret's aim) replaces its node's (OverrideMatrix)
//   Mod: NAME.robot.glb -> joint "seg<i>_*" follows segment i's turn on top of
//        the clip; the AIS block playing picks the clip by name (RobotAnims),
//        none: the rest pose

#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "retroeng/core/animated_model.h"
#include "retroeng/core/phase_ref.h"
#include "assets/model_mesh.h"
#include "assets/texture_store.h"

namespace skynet::formats {
class AisData;
struct EnemyType;
}

namespace skynet::mods {
struct RobotReplacement;
}

namespace skynet::enemies {

class EnemyPart;
struct EnemyModelInfo;

/// A segment as a rig is built from it (Enemy.AddSegments), copied from the
/// robot when a frame catches it: the frame-build thread makes rigs without
/// reading robots, which may die meanwhile. Type and model: session data.
struct RigSegment {
    /// The session's tables and models (a frame's copy names them).
    retroeng::PhaseRef<const formats::EnemyType> type;
    retroeng::PhaseRef<const EnemyModelInfo> model;
    /// Its parent's index among the earlier segments; -1: none.
    int parent = -1;
    retroeng::Vec3 offset;
    float rest_yaw = 0.0f;
    float rest_pitch = 0.0f;
    float roll = 0.0f;

    /// Copies `segments` (depth first, root first) into `out`; `session`:
    /// the clock of the session they live in (null: unchecked).
    static void copy(const std::vector<EnemyPart*>& segments,
                     std::vector<RigSegment>& out,
                     const retroeng::PhaseClock* session = nullptr);
};

/// Port of SkyNet.Game/Enemies/RobotClips.cs: which clip of a whole-robot
/// model (models/NAME.robot.glb) plays for an AIS block (docs/modding.md,
/// Robot template), matched in this order:
/// <code>
///   1. exactly                        "fire 2"
///   2. loosely: case, an exporter's   "Armature|Fire_2", "FIRE.2", "fire2"
///      "object|" prefix and the
///      separators ' ' _ - . ignored
///   3. by its role, a numbered block  "fire 2" -> "fire" (one clip for every
///      fire block)                    takes the clip of its role
/// </code>
/// No match: the robot holds its rest pose while the block plays.
struct RobotClips {
    /// The index in `clips` of the clip block `anim` plays; -1: none.
    static int match(std::string_view anim,
                     const std::vector<std::string>& clips);

    /// A name compared loosely: lower case, without an exporter's "object|"
    /// prefix and the separators.
    static std::string key(std::string_view name);

    /// A numbered block's role ("fire 2" -> "fire"); none when not numbered.
    static std::optional<std::string> role(std::string_view anim);
};

/// Where a robot's drawn look comes from.
enum class RigSource {
    Dos,  ///< The DOS segments and their .3D frames.
    Mod,  ///< A mod's skinned NAME.robot.glb (RobotReplacement).
};

/// A robot type's rig: the AnimatedModel its segments draw through, the
/// segment list it was built from, and, for a mod rig, the clips AIS blocks
/// play. Immutable once built; the model must outlive every instance posed
/// from it (the rig owns a DOS model and keeps a mod's file alive).
class RobotRig {
public:
    /// A segment's rest placement: its offset and turn (Enemy.AddSegments).
    struct Segment {
        retroeng::Vec3 offset;
        retroeng::Quat rest;
    };

    /// The robot's segments as DOS draws them: a node each, a rigid part per
    /// texture word with the model's frames as shapes (built as
    /// ModelMesh::surfaces builds a frame).
    static std::unique_ptr<RobotRig> dos(
        const std::vector<RigSegment>& segments, TextureStore& textures);

    /// The robot as a mod's skinned file draws it: segment i's turn goes to the
    /// joint named "seg<i>_...", block `b`'s clip is the one named as RobotAnims
    /// names it.
    static std::unique_ptr<RobotRig> mod(
        const std::vector<RigSegment>& segments,
        std::shared_ptr<const mods::RobotReplacement> replacement,
        const formats::AisData* ais);

    RigSource source() const { return source_; }
    const retroeng::AnimatedModel& model() const { return *model_; }
    /// The segments, depth first, root first.
    const std::vector<Segment>& segments() const { return segments_; }
    /// DOS: per model material, the surface it draws (texture or flat palette
    /// index).
    const std::vector<std::pair<SurfaceKey, std::optional<GpuTexture>>>&
    surfaces() const {
        return surfaces_;
    }
    /// DOS: per part, its segment.
    const std::vector<int>& part_segments() const { return part_segments_; }
    /// Mod: the file drawn; null: a DOS rig.
    const mods::RobotReplacement* replacement() const {
        return replacement_.get();
    }

    /// The segment node `node` follows; -1: none.
    int segment_of(int node) const {
        if (node < 0 || static_cast<std::size_t>(node) >= node_segment_.size()) {
            return -1;
        }
        return node_segment_[static_cast<std::size_t>(node)];
    }

    /// The clip a block plays (mod rigs); nullopt: none (the rest pose).
    std::optional<std::pair<const retroeng::AnimatedClip*, retroeng::ClipLoop>>
    clip_of(std::uint32_t block_va) const {
        const auto found = clips_.find(block_va);
        if (found == clips_.end()) {
            return std::nullopt;
        }
        return found->second;
    }

    /// A robot template's joint name: its segment's depth-first index and model
    /// in capitals ("seg2_HVYPLSM").
    static std::string joint_name(int index, const std::string& model);

    /// What a segment's joint name starts with: a mod's joint is found by it,
    /// whatever model it names.
    static std::string joint_prefix(int index);

private:
    explicit RobotRig(RigSource source, std::vector<int> node_segment);

    std::optional<retroeng::AnimatedModel> owned_;
    const retroeng::AnimatedModel* model_ = nullptr;
    std::shared_ptr<const mods::RobotReplacement> replacement_;
    RigSource source_ = RigSource::Dos;
    std::vector<Segment> segments_;
    std::vector<std::pair<SurfaceKey, std::optional<GpuTexture>>> surfaces_;
    std::vector<int> part_segments_;
    std::vector<int> node_segment_;
    std::map<std::uint32_t,
             std::pair<const retroeng::AnimatedClip*, retroeng::ClipLoop>>
        clips_;
};

}  // namespace skynet::enemies
