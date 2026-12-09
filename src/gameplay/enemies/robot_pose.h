#pragma once

// Port of SkyNet.Game/Enemies/RobotPose.cs (with RobotShot and RobotLooks):
// one robot's pose of its type's RobotRig, an AnimatedInstance fed each frame
// from a RobotShot and placed in the world (drawn with an identity world). DOS
// rigs take each segment's frame (the AIS script stays the truth) and its
// placement matrix as Enemy::update_transforms makes it (so the joints are the
// static segments' world matrices, bit for bit); mod rigs play the clip of the
// block playing and add the segments' turns.
//
// The robots' looks are headless: a rig per robot type (and per wreck model)
// and a pose per robot. In the enhanced look a mod's NAME.robot.glb (NAME: the
// root's model) is chosen over the DOS segments.

#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <tuple>
#include <vector>

#include "retroeng/core/animated_model.h"
#include "retroeng/core/math.h"
#include "retroeng/render/culling.h"
#include "gameplay/enemies/enemy_models.h"
#include "gameplay/enemies/robot_id.h"
#include "gameplay/enemies/robot_rig.h"
#include "core/look.h"

namespace skynet::formats {
class AisData;
}

namespace skynet {
class TextureStore;
}

namespace skynet::mods {
struct RobotReplacement;
}

namespace skynet::enemies {

class Enemy;

/// A segment as a frame caught it: its model, its placement under its parent
/// now (EnemyPart::local(): a turret's aim), its model frame, where it is in
/// the world.
struct SegmentState {
    retroeng::PhaseRef<const EnemyModelInfo> model;
    retroeng::Mat4 local = retroeng::Mat4::identity();
    int frame = 0;
    retroeng::Mat4 world = retroeng::Mat4::identity();
    /// Shot off (issue #58): not drawn.
    bool gone = false;
};

/// One robot as a frame caught it (EnemyRenderer::capture), pooled: drawn
/// while the next tick runs, after the robot may have died. It names the robot
/// by id and copies all its rig is made from, never pointing at the robot.
class RobotShot {
public:
    /// Catches `robot` as it stands now (its transforms updated first), drawn
    /// at `alpha` between the last two ticks (Interpolation; 1: as it stands);
    /// `look` picks a mod's whole-robot file.
    /// `session`: the clock of the session its models live in (null:
    /// unchecked).
    void catch_robot(Enemy& robot, Look look, std::optional<int> shade,
                     float alpha = 1.0f,
                     const retroeng::PhaseClock* session = nullptr);

    RobotId id() const { return id_; }
    int type_index() const { return type_index_; }
    /// The segments a rig is made from.
    const std::vector<RigSegment>& recipe() const { return recipe_; }
    /// The mod's whole-robot file drawn in the enhanced look; null: DOS's
    /// segments.
    const std::shared_ptr<const mods::RobotReplacement>& mod() const {
        return mod_;
    }
    /// The root's world transform (the pose's AnimatedInstance::placement).
    const retroeng::Mat4& world() const { return world_; }
    /// Indoors, the shade of the level's light where it stands; nullopt:
    /// outdoors.
    std::optional<int> shade() const { return shade_; }
    /// The root script's block playing and how many it has started (a mod clip
    /// restarts on a change).
    std::uint32_t anim_va() const { return anim_va_; }
    int anim_starts() const { return anim_starts_; }
    /// The segments, depth first, root first.
    const std::vector<SegmentState>& segments() const { return segments_; }

private:
    RobotId id_{};
    int type_index_ = 0;
    std::vector<RigSegment> recipe_;
    std::shared_ptr<const mods::RobotReplacement> mod_;
    retroeng::Mat4 world_ = retroeng::Mat4::identity();
    std::optional<int> shade_;
    std::uint32_t anim_va_ = 0;
    int anim_starts_ = 0;
    std::vector<SegmentState> segments_;
};

/// One robot's pose of its type's RobotRig. The rig must outlive the pose.
class RobotPose {
public:
    explicit RobotPose(RobotRig& rig);

    RobotRig& rig() const { return *rig_; }
    retroeng::AnimatedInstance& instance() { return instance_; }
    const retroeng::AnimatedInstance& instance() const { return instance_; }

    /// Poses the shot's robot; `now_ms`: the animation clock (a mod clip's
    /// time). A DOS robot whose segments and place did not change keeps its
    /// joints (the same arithmetic would give the same ones).
    void apply(const RobotShot& shot, std::int64_t now_ms);

    /// Whether the last apply changed the joints.
    bool moved() const { return moved_; }

    /// The posed box a renderer keeps while the pose stands (nullopt: made
    /// again).
    std::optional<retroeng::render::Bounds>& bounds() { return bounds_; }

    /// The level of detail a mod's template draws (-1: none yet, kept between
    /// frames for the hysteresis).
    int& lod() { return lod_; }

private:
    /// A DOS segment's node at the placement its segment has now (the root's
    /// is the world placement).
    void place(int node, retroeng::Mat4& local);
    /// A mod joint: the clip's rotation with its segment's turn from rest put
    /// before it, so a joint left at the template's rest turns exactly as DOS's
    /// segment.
    void turn(int node, retroeng::Trs& local);
    /// A DOS part shows its segment's frame (clamped to the model's).
    void frame(int part, retroeng::ShapeBlend& shape);

    RobotRig* rig_ = nullptr;
    retroeng::AnimatedInstance instance_;
    std::vector<SegmentState> segments_;
    std::uint32_t va_ = 0;
    int starts_ = -1;
    std::int64_t ms_ = -1;
    int lod_ = -1;
    bool posed_ = false;
    bool moved_ = true;
    std::optional<retroeng::render::Bounds> bounds_;
};

/// The robots' looks, headless: a rig per robot type (and per wreck model) and
/// a pose per robot.
class RobotLooks {
public:
    explicit RobotLooks(TextureStore& textures) : textures_(textures) {}

    /// The robots posed now.
    int pose_count() const { return static_cast<int>(poses_.size()); }

    /// The rig the shot's robot draws with in `look`.
    RobotRig& rig(const RobotShot& shot, Look look,
                  const formats::AisData* ais);

    /// A lone model's rig (a wreck part in flight: frame 0).
    RobotRig& single(const EnemyModelInfo& model);

    /// The shot's robot's pose (made on first sight, again when the look or
    /// the mods change its rig).
    RobotPose& pose(const RobotShot& shot, Look look,
                    const formats::AisData* ais);

    /// Forgets the poses of robots not posed since the last sweep (dead, gone
    /// with their map).
    void sweep();

private:
    /// A robot's pose and what chose its rig (the look, a mod's file), and when
    /// last posed.
    struct Posed {
        std::unique_ptr<RobotPose> pose;
        Look look = Look::Original;
        std::shared_ptr<const mods::RobotReplacement> mod;
        int seen = 0;
    };

    TextureStore& textures_;
    std::map<std::tuple<int, std::string, int>, std::unique_ptr<RobotRig>> dos_;
    std::map<const mods::RobotReplacement*, std::unique_ptr<RobotRig>> mods_;
    std::map<std::string, std::unique_ptr<RobotRig>> singles_;
    std::map<RobotId, Posed> poses_;
    int generation_ = 0;
};

}  // namespace skynet::enemies
