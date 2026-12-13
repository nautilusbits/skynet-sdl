#pragma once

// Port of SkyNet.Game/Enemies/AisBrain.cs: the AIS script VM of one actor
// (FUN_0012a500 in v1.00, plus the animation stepper 0x135c70 and the frame
// events FUN_001375b1), ported from the Godot port's enemy_ai.gd. IF, GOTO and
// SOUND run on in the same tick; WAIT, ANIM, SET, SETFN and ADD end it, as the
// DOS handlers' carry flag does. Variables are keyed by the SET byte offset
// into the actor's parameter block (flyer target speed 56, tank speed 48, tank
// heading 44).
//
// CLASSIC runs the script once per DOS frame, as DOS does per rendered frame;
// IMPROVED runs it at script_hz (12 Hz, the Godot port's rate). The animation
// steps every tick.

#include <cstdint>
#include <map>
#include <optional>
#include <vector>

#include "retroeng/core/sim_random.h"
#include "formats/ais_data.h"

namespace skynet::enemies {

/// What an actor perceives in one tick, for the script's predicates: whether
/// the player is seen, his flat distance, his bearing relative to the facing
/// (0..2047, 0 = dead ahead), his absolute DOS angle (0..2047) and whether the
/// last move was blocked. `rand` pins the random predicate (tests); empty rolls
/// the brain's own generator.
struct AisSenses {
    bool see = false;
    float distance = 1e9f;
    int bearing = 0;
    int angle = 0;
    bool blocked = false;
    std::optional<int> rand;

    static AisSenses none() { return AisSenses{}; }
};

/// The AIS script VM of one actor. The AisData (and, in the test constructor,
/// the ops and blocks) must outlive the brain; `type()` points into the data's
/// type table.
/// Where a brain's sound came from: the script's SOUND op or an animation
/// frame event (servos, steps).
enum class AisSoundSource { Script, Frame };

/// Whether a tick steps the animation: a standing CLASSIC walker holds its
/// frame and plays no frame sounds (0x13c810 skips 0x137d8b and 0x137db1).
enum class AnimStep { Run, Hold };

/// When the script runs: IMPROVED at script_hz (Fixed); CLASSIC once a DOS
/// frame (0x12aa00), so a tick is DosFrame or NoFrame.
enum class ScriptClock { Fixed, DosFrame, NoFrame };

class AisBrain {
public:
    /// WAIT counts in 1/70 s.
    static constexpr float tick = 1.0f / 70.0f;
    static constexpr float script_hz = 12.0f;
    /// Runtime animation flags (the stepper's BX): the one-shot ended, the loop
    /// wrapped.
    static constexpr int anim_done = 1;
    static constexpr int anim_wrapped = 2;
    /// Actor flag the tank script tests: movement blocked.
    static constexpr int flag_blocked = 0x1000;
    /// Safety cap on ops per evaluation (scripts are small loops).
    static constexpr int max_ops_per_tick = 64;

    /// A brain over `ais`'s type `type`, its own generator seeded with the type
    /// index.
    AisBrain(const formats::AisData& ais, int type);
    /// The same, drawing from `rng` (the caller keeps the generator).
    AisBrain(const formats::AisData& ais, int type,
             retroeng::SimRandom& rng);
    /// A brain over a hand-built script (tests): the ops and blocks come only
    /// from `ops` / `anims`. Seeds its own generator with 1 unless `rng` is
    /// given.
    AisBrain(const std::map<std::uint32_t, formats::AisOp>& ops,
             const std::map<std::uint32_t, formats::AisAnimBlock>& anims,
             std::uint32_t start, int state = 7,
             const std::vector<formats::AisFrameEvent>* events = nullptr,
             retroeng::SimRandom* rng = nullptr);

    AisBrain(const AisBrain&) = delete;
    AisBrain& operator=(const AisBrain&) = delete;

    int type_index() const { return type_index_; }
    const formats::EnemyType* type() const { return type_; }
    /// The AI state id (2 turret, 6 hover, 7 walker, ...).
    int state() const { return state_; }
    /// The next op's VA; 0 = no script (or it ended: the pose holds).
    std::uint32_t pc() const { return pc_; }
    float wait_left() const { return wait_left_; }
    /// WAIT(n, c != 0): the animation is paused while it waits.
    bool freeze_anim() const { return freeze_anim_; }
    const std::map<int, int>& vars() const { return vars_; }

    std::uint32_t anim_va() const { return anim_va_; }
    const formats::AisAnimBlock* anim() const { return anim_; }
    /// The block's flags with the runtime anim_done/anim_wrapped bits.
    int anim_flags() const { return anim_flags_; }
    /// The model frame shown now.
    int frame() const { return frame_; }
    bool frame_changed() const { return frame_changed_; }
    /// Blocks started so far (a one-shot started again counts): a drawing that
    /// plays its own clip per block restarts it on a change.
    int anim_starts() const { return anim_starts_; }
    /// Frame-event and script sounds of the last tick.
    const std::vector<int>& sounds() const { return sounds_; }
    /// Where each of sounds() came from (same order).
    const std::vector<AisSoundSource>& sound_sources() const {
        return sources_;
    }

    /// A walker whose script starts no looping block (the spider bot): its walk
    /// cycle is one-shot firing blocks, and the script waits for each to end
    /// (DOS runs the script on the stepper's flagged frame).
    bool one_shot_walker() const { return one_shot_walker_; }

    bool has_script() const { return pc_ != 0; }
    bool firing_pose() const {
        return (anim_flags_ & formats::AisAnimBlock::firing_pose) != 0;
    }
    bool looping() const {
        return (anim_flags_ & formats::AisAnimBlock::loop) != 0;
    }
    bool one_shot_done() const {
        return (anim_flags_ & formats::AisAnimBlock::one_shot) != 0 &&
               (anim_flags_ & anim_done) != 0;
    }

    int var(int offset, int fallback) const;
    bool has_var(int offset) const;
    /// The actor's own code writes a variable (the HK's climb cap on 56).
    void set_var(int offset, int value);

    /// True when any block the script can start loops.
    static bool script_loops(const formats::AisData& ais,
                             std::uint32_t start);

    /// Starts a block; a looping block already playing keeps running
    /// (PLAY_ANIM's check).
    void play_anim(std::uint32_t va);

    /// A predicate's value (handlers 0x12a6b8..).
    int predicate(formats::AisPredicate predicate, int arg,
                  const AisSenses& senses);

    /// One AI tick: steps the animation and, by `clock`, the script (dt 0:
    /// the script runs now, the spawn tick). Read frame(), sounds() and
    /// firing_pose() afterwards. Hold: no step, no frame sounds.
    void update(float dt, const AisSenses& senses,
                AnimStep step = AnimStep::Run,
                ScriptClock clock = ScriptClock::Fixed);

    /// Executes ops until one ends the tick (FUN_0012a500).
    void run_script(float dt, const AisSenses& senses);

private:
    void init(const formats::AisData& ais, int type);
    const std::map<std::uint32_t, formats::AisOp>& ops() const;
    const std::map<std::uint32_t, formats::AisAnimBlock>& anims() const;
    const std::vector<formats::AisFrameEvent>& events() const;
    void set_frame(int f);
    void step_anim(float dt);
    bool waits_on_block() const;
    /// CLASSIC: whether this DOS frame runs the script (the stepper's bit 1
    /// for walkers and hovers).
    bool script_frame() const;

    const formats::AisData* ais_ = nullptr;
    const std::map<std::uint32_t, formats::AisOp>* ops_ = nullptr;
    const std::map<std::uint32_t, formats::AisAnimBlock>* anims_ = nullptr;
    const std::vector<formats::AisFrameEvent>* events_ = nullptr;
    retroeng::SimRandom owned_rng_;
    retroeng::SimRandom* rng_ = nullptr;
    std::map<int, int> vars_;
    std::vector<int> sounds_;
    std::vector<AisSoundSource> sources_;
    float script_acc_ = 0.0f;
    ScriptClock clock_ = ScriptClock::Fixed;
    /// The stepper's bits of the last step (DOS [esi+0x6c]); 1 runs the VM.
    int step_bits_ = 1;
    static constexpr int stepper_run = 1;
    float cursor_ = 0.0f;

    int type_index_ = -1;
    const formats::EnemyType* type_ = nullptr;
    int state_ = 0;
    std::uint32_t pc_ = 0;
    float wait_left_ = 0.0f;
    bool freeze_anim_ = false;

    std::uint32_t anim_va_ = 0;
    const formats::AisAnimBlock* anim_ = nullptr;
    int anim_flags_ = 0;
    int frame_ = 0;
    bool frame_changed_ = false;
    int anim_starts_ = 0;
    bool one_shot_walker_ = false;
};

}  // namespace skynet::enemies
