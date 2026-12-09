#pragma once

// Port of SkyNet.Edit/ModelSubject.cs: the model viewer's subject: a .3D or a
// robot, assembled as the game assembles it (Robots::add builds the Enemy, its
// child segments placed as in game), at the origin, facing -Z. A plain model is
// a robot of a one-type table naming it. Its root shows a frame picked by the
// playback: an AIS block, played by the game's stepper (AisBrain), or the .3D's
// frames one at a time at the game's strip rate.

#include <map>
#include <memory>
#include <string>
#include <vector>

#include "retroeng/core/math.h"
#include "retroeng/physics/primitives.h"
#include "editor/play_key.h"
#include "formats/ais_data.h"
#include "gameplay/enemies/enemy_models.h"
#include "gameplay/enemies/robot_anims.h"

namespace retroeng::physics {
class CollisionWorld;
}

namespace skynet::enemies {
class AisBrain;
class Enemy;
class EnemyPart;
class Robots;
}  // namespace skynet::enemies

namespace skynet::editor {

/// What the playback steps through: one of the robot's AIS animation blocks,
/// or every frame of the .3D.
enum class PlaybackSource { Block, AllFrames };

class ModelSubject : public Playback {
public:
    /// A step lands inside its frame: the stepper's cursor is a float.
    static constexpr float step_inside = 0.5f;

    ~ModelSubject();

    ModelSubject(const ModelSubject&) = delete;
    ModelSubject& operator=(const ModelSubject&) = delete;

    /// Names of the AI states (EnemyType::state).
    static const std::map<int, std::string>& state_names();

    // A robot of enemy type `type`; null when the type has no model.
    static std::unique_ptr<ModelSubject> for_robot(
        const formats::AisData& ais, enemies::EnemyModels& models,
        int type);

    /// A .3D (`file`, "BOX.3D") alone; null when missing.
    static std::unique_ptr<ModelSubject> for_model(
        enemies::EnemyModels& models, const std::string& file);

    /// The blocks `type`'s script can start (RobotAnims::of).
    static std::vector<enemies::RobotAnim> anims_of(
        const formats::AisData& ais, const formats::EnemyType* type);

    const std::string& title() const { return title_; }

    /// The assembled robot (a plain model: its root alone).
    enemies::Enemy& robot() { return *robot_; }
    const enemies::Enemy& robot() const { return *robot_; }

    /// The robots context the renderer captures from (one robot).
    enemies::Robots& robots() { return *robots_; }

    /// The robot's type row; null for a plain model.
    const formats::EnemyType* type() const { return type_; }

    /// Every segment, root first.
    std::vector<enemies::EnemyPart*> parts();

    const std::vector<enemies::RobotAnim>& anims() const {
        return anims_;
    }
    PlaybackSource source() const { return source_; }
    void set_source(PlaybackSource value) { source_ = value; }

    /// The block chosen (an index into anims()).
    int anim_index() const { return anim_index_; }

    /// Whether the playback runs (the play button's pause shows between).
    bool playing() const override { return playing_; }
    void toggle_play() override { playing_ = !playing_; }
    void set_playing(bool value) { playing_ = value; }

    /// The root's frame count in the .3D.
    int model_frames() const;

    /// The frame shown, and where it is in its sequence (block entry or .3D
    /// frame).
    int frame() const;
    int step() const { return step_; }
    int steps() const;

    /// Plays block `index` from its start.
    void select(int index);

    /// Steps through the .3D's frames (or back to the block chosen).
    void show(PlaybackSource source);

    /// Moves the playback on by `seconds` while playing.
    void advance(float seconds);

    /// Pauses and moves one step (+-) through the sequence, wrapping.
    void step_by(int delta);

    /// Shows step `step` of the sequence.
    void go_to(int step);

    /// The assembled robot's box (frame 0 of each segment, placed), for the
    /// camera.
    retroeng::physics::Box bounds();

private:
    ModelSubject(std::string title, const formats::AisData& ais,
                 std::unique_ptr<formats::AisData> owned,
                 enemies::EnemyModels& models,
                 std::unique_ptr<retroeng::physics::CollisionWorld> world,
                 int type, const formats::EnemyType* type_row);

    void show_frame(int frame);

    std::string title_;
    std::unique_ptr<formats::AisData> owned_ais_;
    const formats::AisData* ais_ = nullptr;
    std::unique_ptr<retroeng::physics::CollisionWorld> world_;
    std::unique_ptr<enemies::Robots> robots_;
    enemies::Enemy* robot_ = nullptr;
    /// The block player: the game's stepper with no script (Pc 0), so only
    /// PlayAnim moves it.
    std::unique_ptr<enemies::AisBrain> player_;
    const formats::EnemyType* type_ = nullptr;
    std::vector<enemies::RobotAnim> anims_;
    PlaybackSource source_ = PlaybackSource::AllFrames;
    bool playing_ = true;
    int anim_index_ = 0;
    int step_ = 0;
    /// Seconds into the .3D strip's current frame, and into the block played.
    float strip_at_ = 0.0f;
    float block_at_ = 0.0f;
};

}  // namespace skynet::editor
