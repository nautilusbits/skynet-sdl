#include "render/actors/enemy_renderer.h"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

#include "retroeng/core/animated_model.h"
#include "retroeng/core/load_hitches.h"
#include "retroeng/core/math.h"
#include "retroeng/render/animated_mesh.h"
#include "retroeng/render/renderer.h"
#include "retroeng/render/shading.h"
#include "gameplay/enemies/enemy.h"
#include "gameplay/enemies/enemy_part.h"
#include "gameplay/enemies/robots.h"
#include "gameplay/enemies/robot_nav.h"
#include "render/actors/dm_nav_lines.h"
#include "gameplay/enemies/wreckage.h"
#include "render/level.h"
#include "assets/level_draw.h"
#include "assets/mods/robot_replacement.h"
#include "assets/texture_store.h"
#include "world/navigation/nav_lines.h"

namespace skynet::actors {

void RobotFrame::clear() {
    count = 0;
    ais = nullptr;
    wrecks.clear();
    pvs = nullptr;
}

enemies::RobotShot& RobotFrame::next() {
    if (count == static_cast<int>(shots.size())) {
        shots.emplace_back();
    }
    return shots[static_cast<std::size_t>(count++)];
}

EnemyRenderer::EnemyRenderer(retroeng::render::Renderer& renderer,
                             TextureStore& textures,
                             retroeng::render::TextureHandle palette,
                             const Level* level, mods::KeptSurfaces* kept,
                             const retroeng::PhaseClock* session)
    : renderer_(&renderer),
      palette_(palette),
      level_(level),
      looks_(textures),
      replaced_(renderer, palette, textures, kept),
      kept_(kept),
      session_(session) {}

EnemyRenderer::~EnemyRenderer() = default;

Look EnemyRenderer::look() const {
    if (look_override) {
        return *look_override;
    }
    return level_ != nullptr && level_->enhanced() ? Look::Enhanced
                                                   : Look::Original;
}

void EnemyRenderer::draw(enemies::Robots& robots, std::int64_t now_ms) {
    capture(robots, frame_);
    draw(frame_, now_ms);
}

void EnemyRenderer::capture(const enemies::Robots& robots, RobotFrame& frame,
                            float alpha) {
    frame.clear();
    frame.ais = retroeng::PhaseRef<const formats::AisData>(&robots.ais(),
                                                           session_);
    capture_nav(robots, frame);
    if (level_ != nullptr && !level_->outdoor()) {
        frame.pvs = robots.pvs();
    }

    for (const std::unique_ptr<enemies::Enemy>& owned : robots.all()) {
        enemies::Enemy& robot = *owned;
        if (!robot.alive()) {
            continue;
        }

        std::optional<int> shade;
        if (level_ != nullptr && !level_->outdoor()) {
            shade = level_->shade_at(robot.position() +
                                     retroeng::Vec3{0.0f, 40.0f, 0.0f});
        }
        frame.next().catch_robot(robot, look(), shade, alpha, session_);
    }

    // The wreck parts in flight: their own model, frame 0, tumbling.
    for (const enemies::WreckPart& wreck : robots.wreckage().parts()) {
        if (!wreck.live || wreck.model == nullptr) {
            continue;
        }

        std::optional<int> shade;
        if (level_ != nullptr && !level_->outdoor()) {
            shade = level_->shade_at(wreck.position);
        }
        frame.wrecks.push_back(
            RobotPart{{wreck.model, session_}, 0, wreck.world_at(alpha),
                      shade});
    }
}

void EnemyRenderer::capture_nav(const enemies::Robots& robots, RobotFrame& frame) {
    frame.nav_outline = nullptr;
    frame.nav_paths.clear();
    const enemies::RobotNav* nav = robots.nav();
    if (!robots.show_nav || nav == nullptr || nav->meshes().empty()) {
        return;
    }

    // The outlines are one per mesh: built once, uploaded once. A new mesh
    // gets a new outline: frames being drawn keep the old one.
    if (nav_outline_for_ != nav->meshes().front().get()) {
        auto outline = std::make_shared<std::vector<retroeng::render::Vertex>>();
        for (const std::shared_ptr<navigation::NavMesh>& mesh : nav->meshes()) {
            const std::vector<retroeng::render::Vertex> lines =
                navigation::NavLines::outline(*mesh);
            outline->insert(outline->end(), lines.begin(), lines.end());
        }
        nav_outline_ = std::move(outline);
        nav_outline_for_ = nav->meshes().front().get();
    }
    frame.nav_outline = nav_outline_;

    for (const std::unique_ptr<enemies::Enemy>& owned : robots.all()) {
        const enemies::Enemy& robot = *owned;
        if (!robot.alive()) {
            continue;
        }
        navigation::NavLines::path(
            robot.position() + retroeng::Vec3{0.0f, robot.foot_offset(), 0.0f},
            robot.nav_path(), frame.nav_paths);
    }
}

void EnemyRenderer::draw_nav(const RobotFrame& frame) {
    if (frame.nav_outline == nullptr || frame.nav_outline->empty()) {
        return;
    }
    if (!nav_lines_) {
        nav_lines_ = std::make_unique<actors::DmNavLines>(*renderer_);
    }
    nav_lines_->draw(*frame.nav_outline, frame.nav_paths);
}

void EnemyRenderer::look_from_eye(const RobotFrame& frame) {
    if (level_ == nullptr || level_->outdoor()) {
        view_.look(nullptr, retroeng::Vec3{}, visibility::PvsReach::Sight);
        return;
    }

    // Only the enhanced look throws shadows: the second hop.
    const visibility::PvsReach reach = look() == Look::Enhanced
                                           ? visibility::PvsReach::Shadow
                                           : visibility::PvsReach::Sight;
    view_.look(frame.pvs, level_->lod_view().eye, reach);
}

void EnemyRenderer::draw(RobotFrame& frame, std::int64_t now_ms) {
    const Look want = look();
    look_from_eye(frame);
    for (int i = 0; i < frame.count; ++i) {
        const enemies::RobotShot& shot = frame.shots[static_cast<std::size_t>(i)];
        // Its pose is kept (not swept) while it is out of sight.
        enemies::RobotPose& pose = looks_.pose(shot, want, frame.ais.get());
        if (!view_.draws(shot.world().translation())) {
            continue;
        }
        pose.apply(shot, now_ms);
        draw_pose(pose, shot, now_ms);
    }

    draw_nav(frame);

    looks_.sweep();
    for (const RobotPart& wreck : frame.wrecks) {
        if (wreck.model == nullptr ||
            !view_.draws(wreck.world.translation())) {
            continue;
        }

        if (const std::shared_ptr<const ModelMesh> replaced =
                replaced_mesh(*wreck.model, 0)) {
            replaced_.draw(*replaced, wreck.world);
            continue;
        }

        const enemies::RobotRig& rig = looks_.single(*wreck.model);
        retroeng::render::AnimatedMesh& mesh = mesh_of(rig);
        retroeng::AnimatedInstance& rest = rest_of(rig);
        if (const std::optional<retroeng::render::Bounds> bounds =
                mesh.posed(rest)) {
            draw_parts(rig, mesh, rest, wreck.world, *bounds, wreck.shade,
                       now_ms, Skipped::none(), wreck.world.translation());
        }
    }
}

void EnemyRenderer::draw_pose(enemies::RobotPose& pose, const enemies::RobotShot& shot,
                              std::int64_t now_ms) {
    retroeng::render::AnimatedMesh& mesh = mesh_of(pose.rig());
    // The box kept while the joints stand.
    std::optional<retroeng::render::Bounds>& bounds = pose.bounds();
    if (pose.moved() || !bounds) {
        bounds = mesh.posed(pose.instance());
    }
    if (!bounds) {
        return;
    }

    if (pose.rig().source() == enemies::RigSource::Mod) {
        // A mod's template with levels of detail draws the level this frame's
        // view sees; else every part.
        const mods::RobotReplacement* replacement = pose.rig().replacement();
        if (replacement != nullptr && replacement->lods.levels() > 1 &&
            level_ != nullptr) {
            int& lod = pose.lod();
            lod = replacement->lods.pick(lod, level_->lod_view(),
                                         retroeng::Mat4::identity(), *bounds);
            for (const int part : replacement->lods.parts(lod)) {
                mesh.draw_part(*renderer_, pose.instance(), part,
                               retroeng::Mat4::identity(), *bounds,
                               mesh.material_of(part));
            }
            return;
        }

        mesh.draw(*renderer_, pose.instance(), retroeng::Mat4::identity(),
                  *bounds);
        return;
    }

    // A segment a mod replaces is drawn as its replacement, its own parts
    // skipped.
    Skipped skipped = Skipped::none();
    const std::vector<enemies::SegmentState>& segments = shot.segments();
    for (std::size_t s = 0;
         s < segments.size() && static_cast<int>(s) < Skipped::max; ++s) {
        const enemies::SegmentState& segment = segments[s];
        if (segment.gone) {
            skipped = skipped.with(static_cast<int>(s));  // shot off (#58)
            continue;
        }

        if (segment.model == nullptr) {
            continue;
        }

        if (const std::shared_ptr<const ModelMesh> replaced =
                replaced_mesh(*segment.model, segment.frame)) {
            replaced_.draw(*replaced, segment.world);
            skipped = skipped.with(static_cast<int>(s));
        }
    }

    draw_parts(pose.rig(), mesh, pose.instance(), retroeng::Mat4::identity(),
               *bounds, shot.shade(), now_ms, skipped,
               shot.world().translation());
}

void EnemyRenderer::draw_parts(
    const enemies::RobotRig& rig, const retroeng::render::AnimatedMesh& mesh,
    const retroeng::AnimatedInstance& instance, const retroeng::Mat4& world,
    const retroeng::render::Bounds& bounds, std::optional<int> shade,
    std::int64_t now_ms, Skipped skipped, const retroeng::Vec3& at) {
    const retroeng::AnimatedModel& model = mesh.model();
    const std::vector<retroeng::AnimatedPart>& parts = model.parts();
    const std::vector<int>& part_segments = rig.part_segments();
    const std::vector<std::pair<SurfaceKey, std::optional<GpuTexture>>>&
        surfaces = rig.surfaces();
    const bool far = shadowless_at(at);

    for (std::size_t p = 0; p < parts.size(); ++p) {
        if (p >= part_segments.size()) {
            break;
        }
        if (skipped.has(part_segments[p])) {
            continue;
        }

        retroeng::render::Material material =
            mesh.material_of(static_cast<int>(p));
        if (shade) {
            material.shade = *shade;
        }
        if (far) {
            material.shadowless = true;
        }

        int texture_frame = 0;
        const int material_index = parts[p].material;
        if (material_index >= 0 &&
            static_cast<std::size_t>(material_index) < surfaces.size()) {
            const std::optional<GpuTexture>& texture =
                surfaces[static_cast<std::size_t>(material_index)].second;
            if (texture) {
                texture_frame = texture->frame_at(now_ms);
            }
        }

        mesh.draw_part(*renderer_, instance, static_cast<int>(p), world, bounds,
                       material, texture_frame);
    }
}

bool EnemyRenderer::shadowless_at(const retroeng::Vec3& at) const {
    if (level_ == nullptr || look() != Look::Enhanced) {
        return false;
    }

    // The robots draw after the level, which set this frame's eye.
    const Sky sky = level_->outdoor() ? Sky::Outdoors : Sky::Indoors;
    return robot_shadowless(sky, at, level_->lod_view().eye);
}

retroeng::render::AnimatedMesh& EnemyRenderer::mesh_of(const enemies::RobotRig& rig) {
    const auto found = meshes_.find(&rig);
    if (found != meshes_.end()) {
        return *found->second;
    }

    const auto started = std::chrono::steady_clock::now();
    std::vector<retroeng::render::Material> materials;
    if (rig.replacement() != nullptr) {
        for (const mods::ReplacementSurface& surface :
             rig.replacement()->surfaces) {
            materials.push_back(mods::ReplacementMesh::material(
                *renderer_, palette_, surface, kept_));
        }
    } else {
        for (const auto& surface : rig.surfaces()) {
            materials.push_back(ModelMesh::material_for(
                surface.first, surface.second, palette_,
                retroeng::render::RenderState::solid()));
        }
    }

    std::unique_ptr<retroeng::render::AnimatedMesh> mesh =
        std::make_unique<retroeng::render::AnimatedMesh>(
            *renderer_, rig.model(), materials.data(), materials.size());
    retroeng::render::AnimatedMesh& made = *mesh;
    meshes_.emplace(&rig, std::move(mesh));
    retroeng::devtools::LoadHitches::since("robot mesh", started);
    return made;
}

retroeng::AnimatedInstance& EnemyRenderer::rest_of(const enemies::RobotRig& rig) {
    const auto found = rests_.find(&rig);
    if (found != rests_.end()) {
        return *found->second;
    }

    std::unique_ptr<retroeng::AnimatedInstance> rest =
        std::make_unique<retroeng::AnimatedInstance>(rig.model());
    retroeng::AnimatedInstance& made = *rest;
    rests_.emplace(&rig, std::move(rest));
    return made;
}

std::shared_ptr<const ModelMesh> EnemyRenderer::replaced_mesh(
    const enemies::EnemyModelInfo& model, int frame) {
    if (look() != Look::Enhanced || model.model == nullptr) {
        return nullptr;
    }

    const int last = std::max(model.frames - 1, 0);
    return replaced_.mesh(model.file, *model.model,
                          std::clamp(frame, 0, last));
}

std::vector<retroeng::render::Material> EnemyRenderer::materials() const {
    std::vector<retroeng::render::Material> out;
    for (const auto& entry : meshes_) {
        const retroeng::render::AnimatedMesh& mesh = *entry.second;
        const int count = static_cast<int>(mesh.model().parts().size());
        for (int part = 0; part < count; ++part) {
            out.push_back(mesh.material_of(part));
        }
    }

    for (const retroeng::render::Material& material : replaced_.materials()) {
        out.push_back(material);
    }
    return out;
}

void EnemyRenderer::warm_up() {
    retroeng::render::Material material = retroeng::render::Material::flat_index(
        0, palette_, retroeng::render::RenderState::solid());
    material.shading = retroeng::render::Shading::Lit;
    renderer_->warm_up_skinned(&material, 1);
}

}  // namespace skynet::actors
