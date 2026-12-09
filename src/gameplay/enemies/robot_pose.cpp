#include "gameplay/enemies/robot_pose.h"

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "retroeng/core/animated_model.h"
#include "retroeng/core/math.h"
#include "formats/ais_data.h"
#include "formats/model3d.h"
#include "gameplay/enemies/ais_brain.h"
#include "gameplay/enemies/enemy.h"
#include "gameplay/enemies/enemy_part.h"
#include "assets/mods/mod_content.h"
#include "assets/mods/robot_replacement.h"

namespace skynet::enemies {
namespace {

constexpr float ms_per_second = 1000.0f;

/// Whether two catches of a robot pose it alike (models, turns, frames,
/// places, shot-off parts).
bool same_segments(const std::vector<SegmentState>& a,
                   const std::vector<SegmentState>& b) {
    if (a.size() != b.size()) {
        return false;
    }

    for (std::size_t i = 0; i < a.size(); ++i) {
        const SegmentState& x = a[i];
        const SegmentState& y = b[i];
        if (x.model.get() != y.model.get() || x.frame != y.frame ||
            x.gone != y.gone || x.local != y.local || x.world != y.world) {
            return false;
        }
    }
    return true;
}

std::string lower(std::string text) {
    for (char& c : text) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return text;
}

/// A file name without its folder and extension ("T800PST.3D" -> "T800PST").
std::string stem_of(const std::string& file) {
    const std::size_t slash = file.find_last_of("/\\");
    std::string name =
        slash == std::string::npos ? file : file.substr(slash + 1);
    const std::size_t dot = name.find_last_of('.');
    if (dot != std::string::npos) {
        name.erase(dot);
    }
    return name;
}

/// The mod's whole-robot file drawn for `robot` in `look`; null: DOS's
/// segments.
std::shared_ptr<const mods::RobotReplacement> mod_of(const Enemy& robot,
                                                     Look look) {
    if (look != Look::Enhanced || !mods::ModContent::has_models() ||
        robot.root().model == nullptr) {
        return nullptr;
    }
    return mods::ModContent::robot(stem_of(robot.root().model->file));
}

/// The replacement a pose in `look` draws (a shot caught in another look
/// may hold one).
const mods::RobotReplacement* drawn_mod(const RobotShot& shot, Look look) {
    return look == Look::Enhanced ? shot.mod().get() : nullptr;
}

}  // namespace

void RobotShot::catch_robot(Enemy& robot, Look look,
                            std::optional<int> shade, float alpha,
                            const retroeng::PhaseClock* session) {
    robot.update_transforms();
    id_ = robot.serial();
    type_index_ = robot.type_index();
    RigSegment::copy(robot.segments(), recipe_, session);
    mod_ = mod_of(robot, look);
    world_ = robot.drawn_root(alpha);
    shade_ = shade;

    // The pose glides from the previous tick to this one: every part is moved by
    // the same rigid step (its own space -> the drawn root's).
    retroeng::Mat4 inverse = retroeng::Mat4::identity();
    if (!robot.root().world.try_invert(inverse)) {
        inverse = retroeng::Mat4::identity();
    }
    const retroeng::Mat4 glide = inverse * world_;

    const AisBrain* script = robot.brain();
    anim_va_ = script != nullptr ? script->anim_va() : 0;
    anim_starts_ = script != nullptr ? script->anim_starts() : 0;

    segments_.clear();
    for (EnemyPart* part : robot.segments()) {
        segments_.push_back(SegmentState{{part->model, session},
                                         part->local(),
                                         part->frame, part->world * glide,
                                         part->gone});
    }
}

RobotPose::RobotPose(RobotRig& rig) : rig_(&rig), instance_(rig.model()) {
    if (rig.source() == RigSource::Dos) {
        instance_.matrix_override = [this](int node, retroeng::Mat4& local) {
            place(node, local);
        };
        instance_.reshape = [this](int part, retroeng::ShapeBlend& shape) {
            frame(part, shape);
        };
    } else {
        instance_.node_override = [this](int node, retroeng::Trs& local) {
            turn(node, local);
        };
    }
}

void RobotPose::apply(const RobotShot& shot, std::int64_t now_ms) {
    // A DOS pose is its segments and place alone: unchanged, the joints stand
    // (a robot at rest costs no compose).
    const bool dos = rig_->source() == RigSource::Dos;
    moved_ = !dos || !posed_ || shot.world() != instance_.placement ||
             !same_segments(shot.segments(), segments_);
    if (!moved_) {
        return;
    }

    posed_ = true;
    segments_ = shot.segments();
    instance_.placement = shot.world();
    if (dos) {
        instance_.repose();
        return;
    }

    if (shot.anim_starts() != starts_ || shot.anim_va() != va_) {
        starts_ = shot.anim_starts();
        va_ = shot.anim_va();
        const auto clip = rig_->clip_of(shot.anim_va());
        if (clip) {
            instance_.play(*clip->first, clip->second);
        } else {
            instance_.back_to_rest();
        }
    }

    const float seconds =
        ms_ < 0
            ? 0.0f
            : static_cast<float>(std::max<std::int64_t>(now_ms - ms_, 0)) /
                  ms_per_second;
    ms_ = now_ms;
    instance_.advance(seconds);
}

void RobotPose::place(int node, retroeng::Mat4& local) {
    const int segment = rig_->segment_of(node);
    if (segment > 0 && static_cast<std::size_t>(segment) < segments_.size()) {
        local = segments_[static_cast<std::size_t>(segment)].local;
    }
}

void RobotPose::turn(int node, retroeng::Trs& local) {
    const int segment = rig_->segment_of(node);
    if (segment <= 0 ||
        static_cast<std::size_t>(segment) >= segments_.size()) {
        return;
    }

    if (segments_[static_cast<std::size_t>(segment)].gone) {
        // Shot off (issue #58): what is skinned to it collapses.
        local.scale = retroeng::Vec3::zero();
        return;
    }

    const retroeng::Quat now = retroeng::quat_from_rotation_matrix(
        segments_[static_cast<std::size_t>(segment)].local);
    local.rotation =
        retroeng::normalize(local.rotation *
                            retroeng::conjugate(
                                rig_->segments()[static_cast<std::size_t>(segment)]
                                    .rest) *
                            now);
}

void RobotPose::frame(int part, retroeng::ShapeBlend& shape) {
    const std::vector<int>& part_segments = rig_->part_segments();
    if (part < 0 || static_cast<std::size_t>(part) >= part_segments.size()) {
        return;
    }

    const int segment = part_segments[static_cast<std::size_t>(part)];
    if (segment < 0 ||
        static_cast<std::size_t>(segment) >= segments_.size()) {
        return;
    }

    const std::vector<retroeng::AnimatedPart>& parts = rig_->model().parts();
    if (static_cast<std::size_t>(part) >= parts.size()) {
        return;
    }

    const int count =
        static_cast<int>(parts[static_cast<std::size_t>(part)].shapes.size());
    if (count <= 0) {
        return;
    }

    shape = retroeng::ShapeBlend::exact(std::clamp(
        segments_[static_cast<std::size_t>(segment)].frame, 0, count - 1));
}

RobotRig& RobotLooks::rig(const RobotShot& shot, Look look,
                          const formats::AisData* ais) {
    const std::vector<RigSegment>& segments = shot.recipe();

    if (const mods::RobotReplacement* key = drawn_mod(shot, look)) {
        auto found = mods_.find(key);
        if (found == mods_.end()) {
            found =
                mods_.emplace(key, RobotRig::mod(segments, shot.mod(), ais))
                    .first;
        }
        return *found->second;
    }

    const EnemyModelInfo* root =
        segments.empty() ? nullptr : segments.front().model.get();
    const std::string file = root != nullptr ? root->file : std::string();
    const auto key =
        std::make_tuple(shot.type_index(), file,
                        static_cast<int>(segments.size()));
    auto found = dos_.find(key);
    if (found == dos_.end()) {
        found = dos_.emplace(key, RobotRig::dos(segments, textures_)).first;
    }
    return *found->second;
}

RobotRig& RobotLooks::single(const EnemyModelInfo& model) {
    const std::string key = lower(model.file);
    auto found = singles_.find(key);
    if (found == singles_.end()) {
        RigSegment lone;
        // Unchecked: the wreck part's own reference was checked by the draw.
        lone.model = retroeng::PhaseRef<const EnemyModelInfo>(&model, nullptr);
        found = singles_.emplace(key, RobotRig::dos({lone}, textures_)).first;
    }
    return *found->second;
}

RobotPose& RobotLooks::pose(const RobotShot& shot, Look look,
                            const formats::AisData* ais) {
    const mods::RobotReplacement* replacement = drawn_mod(shot, look);
    auto found = poses_.find(shot.id());
    const bool stale = found == poses_.end() || found->second.look != look ||
                       replacement != found->second.mod.get();
    if (stale) {
        Posed entry;
        entry.pose = std::make_unique<RobotPose>(rig(shot, look, ais));
        entry.look = look;
        entry.mod = replacement != nullptr ? shot.mod() : nullptr;
        found = poses_.insert_or_assign(shot.id(), std::move(entry)).first;
    }

    found->second.seen = generation_;
    return *found->second.pose;
}

void RobotLooks::sweep() {
    for (auto it = poses_.begin(); it != poses_.end();) {
        if (it->second.seen != generation_) {
            it = poses_.erase(it);
        } else {
            ++it;
        }
    }
    ++generation_;
}

}  // namespace skynet::enemies
