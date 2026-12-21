#pragma once

// Port of SkyNet.Game/Enemies/EnemyRenderer.cs: draws the live robots through
// the engine's animated models, one RobotRig per robot type (its AnimatedMesh
// made on first use) and one RobotPose per robot.
//
//   capture (simulation): robot -> RobotShot (root world, segments'
//       turn/frame/world, AIS block)
//   draw: RobotShot -> RobotPose::apply -> AnimatedMesh::draw_part per part
//       (shade, texture frame)
//
// Indoors a robot is drawn at the shade of the level's light where it stands
// (Level::shade_at). Load the level with `static_robots: false` so the frame-0
// robots are not also in the world mesh. In the enhanced look a mod's
// NAME.robot.glb replaces the whole robot (RobotReplacement); else a segment
// whose model a mod replaces is drawn as the replacement for its frame
// (ReplacedModels), at the segment's transform. Hit spheres and AI stay DOS's.
// Indoors a robot or wreck no eye can see, nor its shadow, is skipped
// (the map's CellPvs through PvsView).

#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

#include "retroeng/core/animated_model.h"
#include "retroeng/core/math.h"
#include "retroeng/core/phase_ref.h"
#include "retroeng/render/culling.h"
#include "retroeng/render/handles.h"
#include "retroeng/render/material.h"
#include "retroeng/render/vertex.h"
#include "gameplay/enemies/enemy_models.h"
#include "gameplay/enemies/robot_pose.h"
#include "core/look.h"
#include "assets/model_mesh.h"
#include "assets/mods/replacement_mesh.h"
#include "world/visibility/pvs_view.h"

namespace retroeng {
class AnimatedInstance;
}

namespace retroeng::render {
class AnimatedMesh;
class Renderer;
}  // namespace retroeng::render

namespace skynet {
class Level;
class TextureStore;
}  // namespace skynet

namespace skynet::actors {
class DmNavLines;
}  // namespace skynet::actors

namespace skynet::navigation {
class NavMesh;
}  // namespace skynet::navigation

namespace skynet::enemies {
class Robots;
}  // namespace skynet::enemies

namespace skynet::actors {


/// A wreck part to draw: its model, frame, world transform and indoor shade.
struct RobotPart {
    retroeng::PhaseRef<const enemies::EnemyModelInfo> model;
    int frame = 0;
    retroeng::Mat4 world = retroeng::Mat4::identity();
    std::optional<int> shade;
};

/// The robots' poses for one frame (EnemyRenderer::capture), pooled: drawn
/// while the next tick runs.
class RobotFrame {
public:
    void clear();

    /// The robots caught (the first `count` of `shots`).
    int count = 0;
    /// The session's robot tables.
    retroeng::PhaseRef<const formats::AisData> ais;
    std::vector<enemies::RobotShot> shots;
    std::vector<RobotPart> wrecks;

    /// Console `navmesh on`: the walkers' meshes outlined (made once per mesh,
    /// shared with the renderer) and each robot's path ahead.
    std::shared_ptr<const std::vector<retroeng::render::Vertex>> nav_outline;
    std::vector<retroeng::render::Vertex> nav_paths;

    /// The indoor map's cell PVS (null: every robot drawn).
    std::shared_ptr<const visibility::CellPvs> pvs;

    /// The next pooled shot.
    enemies::RobotShot& next();
};

class EnemyRenderer {
public:
    /// `kept`: the mods' surfaces kept across maps; null: made in the map's
    /// scope. `session`: the clock of the session the robots' tables and
    /// models live in, checked where a frame's references are drawn (null:
    /// unchecked, a single-thread user).
    EnemyRenderer(retroeng::render::Renderer& renderer, TextureStore& textures,
                  retroeng::render::TextureHandle palette,
                  const Level* level = nullptr,
                  mods::KeptSurfaces* kept = nullptr,
                  const retroeng::PhaseClock* session = nullptr);
    /// Out of line: the nav lines are only forward declared here.
    ~EnemyRenderer();

    /// The animated meshes made so far (one per robot type and wreck model).
    int meshes_built() const {
        return static_cast<int>(meshes_.size());
    }

    /// The look drawn whatever the level's (the editor's model viewer compares
    /// a replacement with the original); nullopt: the level's.
    std::optional<Look> look_override;

    /// Queues every visible robot (alive, not hidden) for this frame.
    void draw(enemies::Robots& robots, std::int64_t now_ms);

    /// The poses of every visible robot's segments and of the wreck parts in
    /// flight, for a draw on another thread (draw(RobotFrame&, ...)). `alpha`:
    /// how far the frame is between the last two ticks (Interpolation; 1: the
    /// tick's own pose).
    void capture(const enemies::Robots& robots, RobotFrame& frame, float alpha = 1.0f);

    /// Queues the robots as `frame` caught them.
    void draw(RobotFrame& frame, std::int64_t now_ms);

    /// The materials of every mesh built so far, for Renderer::warm_up.
    std::vector<retroeng::render::Material> materials() const;

    /// Console `navmesh on`: draws the walkers' nav mesh and paths.
    void draw_nav(const RobotFrame& frame);

    /// Makes the skinned pipelines the robots draw with (every DOS robot part
    /// is a solid palette surface), so the first robot seen doesn't wait for
    /// them.
    void warm_up();

private:
    /// The walkers' nav outlines and paths for `frame` (capture's; the draw
    /// reads them).
    void capture_nav(const enemies::Robots& robots, RobotFrame& frame);

    /// Segments whose parts are not drawn (a bit each).
    struct Skipped {
        static constexpr int max = 64;
        std::uint64_t bits = 0;

        static Skipped none() { return Skipped{}; }
        Skipped with(int segment) const {
            return Skipped{bits | (std::uint64_t{1} << segment)};
        }
        bool has(int segment) const {
            return segment >= 0 && segment < max &&
                   (bits & (std::uint64_t{1} << segment)) != 0;
        }
    };

    Look look() const;

    /// A rig's GPU mesh, made on first use: DOS surfaces as the static models'
    /// materials, a mod's glTF materials as its replacement surfaces.
    retroeng::render::AnimatedMesh& mesh_of(const enemies::RobotRig& rig);
    /// A wreck model's instance, at rest (frame 0): one per rig, shared by
    /// every wreck of it.
    retroeng::AnimatedInstance& rest_of(const enemies::RobotRig& rig);

    /// A mod's replacement of the model's frame, in the enhanced look only.
    std::shared_ptr<const ModelMesh> replaced_mesh(const enemies::EnemyModelInfo& model,
                                                   int frame);

    void draw_pose(enemies::RobotPose& pose, const enemies::RobotShot& shot,
                   std::int64_t now_ms);
    /// A DOS rig's parts but the skipped segments', at the indoor shade and
    /// each texture's frame; standing at `at`, shadowless when far
    /// (shadowless_at).
    void draw_parts(const enemies::RobotRig& rig, const retroeng::render::AnimatedMesh& mesh,
                    const retroeng::AnimatedInstance& instance,
                    const retroeng::Mat4& world,
                    const retroeng::render::Bounds& bounds,
                    std::optional<int> shade, std::int64_t now_ms,
                    Skipped skipped, const retroeng::Vec3& at);
    /// Points the culling at this frame's eye (the level's view).
    void look_from_eye(const RobotFrame& frame);

    /// Whether a robot or a wreck at `at` casts no shadow this frame: the
    /// enhanced look's outdoor maps, past robot_shadow_reach from the eye.
    bool shadowless_at(const retroeng::Vec3& at) const;

    retroeng::render::Renderer* renderer_ = nullptr;
    retroeng::render::TextureHandle palette_;
    const Level* level_ = nullptr;
    enemies::RobotLooks looks_;
    std::map<const enemies::RobotRig*, std::unique_ptr<retroeng::render::AnimatedMesh>>
        meshes_;
    mods::ReplacedModels replaced_;
    /// The mods' surfaces kept across maps (null: made in the map's scope).
    mods::KeptSurfaces* kept_ = nullptr;
    const retroeng::PhaseClock* session_ = nullptr;

    // Console `navmesh on`: the lines and the outline built for the mesh they
    // were made from (one per map).
    std::unique_ptr<actors::DmNavLines> nav_lines_;
    const navigation::NavMesh* nav_outline_for_ = nullptr;
    std::shared_ptr<const std::vector<retroeng::render::Vertex>> nav_outline_;
    std::map<const enemies::RobotRig*, std::unique_ptr<retroeng::AnimatedInstance>>
        rests_;
    /// The frame draw(Robots&, ...) captures into (a draw on the simulation's
    /// thread).
    RobotFrame frame_;
    /// This frame's culling (look_from_eye).
    visibility::PvsView view_;
};

}  // namespace skynet::actors
