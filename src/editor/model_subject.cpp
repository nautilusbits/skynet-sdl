#include "editor/model_subject.h"

#include <algorithm>
#include <cstdint>
#include <map>
#include <utility>

#include "retroeng/physics/collision_world.h"
#include "gameplay/enemies/ais_brain.h"
#include "gameplay/enemies/enemy.h"
#include "gameplay/enemies/enemy_part.h"
#include "gameplay/enemies/robots.h"

namespace skynet::editor {
namespace {

/// The stepper's ops for a subject: none (Pc 0), so only play_anim moves it.
const std::map<std::uint32_t, formats::AisOp>& no_ops() {
    static const std::map<std::uint32_t, formats::AisOp> empty;
    return empty;
}

std::string stem_of(const std::string& file) {
    std::size_t start = 0;
    const std::size_t slash = file.find_last_of("/\\");
    if (slash != std::string::npos) {
        start = slash + 1;
    }
    const std::size_t dot = file.find_last_of('.');
    if (dot == std::string::npos || dot < start) {
        return file.substr(start);
    }
    return file.substr(start, dot - start);
}

}  // namespace

ModelSubject::ModelSubject(
    std::string title, const formats::AisData& ais,
    std::unique_ptr<formats::AisData> owned,
    enemies::EnemyModels& models,
    std::unique_ptr<retroeng::physics::CollisionWorld> world, int type,
    const formats::EnemyType* type_row)
    : title_(std::move(title)),
      owned_ais_(std::move(owned)),
      ais_(owned_ais_ ? owned_ais_.get() : &ais),
      world_(std::move(world)),
      robots_(std::make_unique<enemies::Robots>(*ais_, models, *world_)),
      player_(std::make_unique<enemies::AisBrain>(no_ops(), ais_->anims(),
                                                       0)),
      type_(type_row) {
    robot_ = &robots_->add(type, retroeng::Vec3{0.0f, 0.0f, 0.0f});
    anims_ = anims_of(*ais_, robot_->type());
    source_ = anims_.empty() ? PlaybackSource::AllFrames
                             : PlaybackSource::Block;
    // The walk (or another loop) first: what the robot does most.
    int first = 0;
    for (std::size_t i = 0; i < anims_.size(); ++i) {
        if ((anims_[i].block.flags & formats::AisAnimBlock::loop) != 0) {
            first = static_cast<int>(i);
            break;
        }
    }
    select(first);
}

ModelSubject::~ModelSubject() = default;

const std::map<int, std::string>& ModelSubject::state_names() {
    static const std::map<int, std::string> names{
        {2, "turret"},   {6, "hover"},        {7, "walker"},
        {8, "head"},     {9, "flyer"},        {10, "machine"},
        {11, "path vehicle"}, {12, "dormant trap"}, {13, "tank"},
    };
    return names;
}

std::unique_ptr<ModelSubject> ModelSubject::for_robot(
    const formats::AisData& ais, enemies::EnemyModels& models,
    int type) {
    const std::vector<formats::EnemyType>& types = ais.types();
    if (type < 0 || type >= static_cast<int>(types.size()) ||
        models.get(types[type].model_file) == nullptr) {
        return nullptr;
    }

    const formats::EnemyType& row = types[type];
    return std::unique_ptr<ModelSubject>(new ModelSubject(
        row.name + " (type " + std::to_string(type) + ")", ais, nullptr,
        models, std::make_unique<retroeng::physics::CollisionWorld>(), type,
        &row));
}

std::unique_ptr<ModelSubject> ModelSubject::for_model(
    enemies::EnemyModels& models, const std::string& file) {
    if (models.get(file) == nullptr) {
        return nullptr;
    }

    formats::EnemyType row;
    row.index = 0;
    row.name = stem_of(file);
    row.model_file = file;
    std::vector<formats::EnemyType> types{row};
    std::unique_ptr<formats::AisData> ais = std::make_unique<formats::AisData>(
        formats::AisData::v101(), std::move(types),
        std::vector<formats::AmmoType>{}, std::vector<formats::AisOp>{},
        std::vector<formats::AisAnimBlock>{});
    formats::AisData* raw = ais.get();
    return std::unique_ptr<ModelSubject>(new ModelSubject(
        file, *raw, std::move(ais), models,
        std::make_unique<retroeng::physics::CollisionWorld>(), 0, nullptr));
}

std::vector<enemies::RobotAnim> ModelSubject::anims_of(
    const formats::AisData& ais, const formats::EnemyType* type) {
    return enemies::RobotAnims::of(ais, type);
}

std::vector<enemies::EnemyPart*> ModelSubject::parts() {
    return robot_->root().walk();
}

int ModelSubject::model_frames() const {
    const enemies::EnemyModelInfo* model = robot_->root().model;
    return model != nullptr ? model->frames : 1;
}

int ModelSubject::frame() const { return robot_->root().frame; }

int ModelSubject::steps() const {
    if (source_ == PlaybackSource::Block && !anims_.empty()) {
        return static_cast<int>(
            anims_[static_cast<std::size_t>(anim_index_)]
                .block.frames.size());
    }
    return model_frames();
}

void ModelSubject::select(int index) {
    if (anims_.empty()) {
        show(PlaybackSource::AllFrames);
        return;
    }

    source_ = PlaybackSource::Block;
    anim_index_ =
        std::clamp(index, 0, static_cast<int>(anims_.size()) - 1);
    go_to(0);
}

void ModelSubject::show(PlaybackSource source) {
    if (source == PlaybackSource::Block && !anims_.empty()) {
        select(anim_index_);
        return;
    }

    source_ = PlaybackSource::AllFrames;
    go_to(0);
}

void ModelSubject::advance(float seconds) {
    if (!playing_ || seconds <= 0.0f) {
        return;
    }

    if (source_ == PlaybackSource::Block) {
        // The stepper shows the frame; the step shown beside it follows the
        // same cursor (fps x time).
        if (anims_.empty()) {
            show(PlaybackSource::AllFrames);
            return;
        }
        const formats::AisAnimBlock& block =
            anims_[static_cast<std::size_t>(anim_index_)].block;
        player_->update(seconds, enemies::AisSenses::none());
        block_at_ += seconds;
        const int cursor = static_cast<int>(block_at_ * block.fps());
        const int count = steps();
        if (count <= 0) {
            return;
        }
        step_ = (block.flags & formats::AisAnimBlock::one_shot) != 0
                    ? std::min(cursor, count - 1)
                    : cursor % count;
        show_frame(player_->frame());
        return;
    }

    strip_at_ += seconds;
    const int advanced =
        static_cast<int>(strip_at_ * enemies::Enemy::strip_fps);
    strip_at_ -=
        static_cast<float>(advanced) / enemies::Enemy::strip_fps;
    const int frames = model_frames();
    if (frames <= 0) {
        return;
    }
    go_to((step_ + advanced) % frames);
}

void ModelSubject::step_by(int delta) {
    playing_ = false;
    const int count = steps();
    if (count <= 0) {
        return;
    }
    go_to(((step_ + delta) % count + count) % count);
}

void ModelSubject::go_to(int step) {
    step_ = std::clamp(step, 0, std::max(0, steps() - 1));
    if (source_ == PlaybackSource::AllFrames) {
        show_frame(step_);
        return;
    }

    // The stepper from the block's start, on to the step (the block's own
    // fps: one step = 1/fps s).
    const formats::AisAnimBlock& block =
        anims_[static_cast<std::size_t>(anim_index_)].block;
    player_->play_anim(0);
    player_->play_anim(block.va);
    block_at_ = step_ > 0 && block.fps() > 0.0f
                    ? (static_cast<float>(step_) + step_inside) / block.fps()
                    : 0.0f;
    if (step_ > 0 && block.fps() > 0.0f) {
        player_->update(block_at_, enemies::AisSenses::none());
    }

    show_frame(step_ < static_cast<int>(block.frames.size())
                   ? block.frames[static_cast<std::size_t>(step_)].frame
                   : player_->frame());
}

void ModelSubject::show_frame(int frame) {
    robot_->root().frame =
        std::clamp(frame, 0, std::max(0, model_frames() - 1));
}

retroeng::physics::Box ModelSubject::bounds() {
    robot_->update_transforms();
    retroeng::physics::Box box = retroeng::physics::Box::empty();
    for (enemies::EnemyPart* part : robot_->root().walk()) {
        const enemies::EnemyModelInfo* model = part->model;
        if (model == nullptr) {
            continue;
        }
        for (int i = 0; i < 8; ++i) {
            const retroeng::Vec3 corner{
                (i & 1) != 0 ? model->bounds.max.x : model->bounds.min.x,
                (i & 2) != 0 ? model->bounds.max.y : model->bounds.min.y,
                (i & 4) != 0 ? model->bounds.max.z : model->bounds.min.z};
            box = box.include(part->world.transform_point(corner));
        }
    }
    return box.is_empty()
               ? retroeng::physics::Box{retroeng::Vec3{-30.0f, -30.0f, -30.0f},
                                        retroeng::Vec3{30.0f, 30.0f, 30.0f}}
               : box;
}

}  // namespace skynet::editor
