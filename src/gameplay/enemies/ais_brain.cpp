#include "gameplay/enemies/ais_brain.h"

#include <algorithm>
#include <climits>
#include <cmath>
#include <set>
#include <utility>

namespace skynet::enemies {

using formats::AisAnimBlock;
using formats::AisCompare;
using formats::AisFrameEvent;
using formats::AisOp;
using formats::AisOpKind;
using formats::AisPredicate;
using formats::EnemyType;

AisBrain::AisBrain(const formats::AisData& ais, int type)
    : ais_(&ais),
      owned_rng_(static_cast<std::uint64_t>(type)),
      rng_(&owned_rng_) {
    init(ais, type);
}

AisBrain::AisBrain(const formats::AisData& ais, int type,
                   retroeng::SimRandom& rng)
    : ais_(&ais), owned_rng_(1), rng_(&rng) {
    init(ais, type);
}

AisBrain::AisBrain(const std::map<std::uint32_t, AisOp>& ops,
                   const std::map<std::uint32_t, AisAnimBlock>& anims,
                   std::uint32_t start, int state,
                   const std::vector<AisFrameEvent>* events,
                   retroeng::SimRandom* rng)
    : ops_(&ops),
      anims_(&anims),
      events_(events),
      owned_rng_(1),
      rng_(rng != nullptr ? rng : &owned_rng_),
      state_(state),
      pc_(start) {}

void AisBrain::init(const formats::AisData& ais, int type) {
    type_index_ = type;
    type_ = type >= 0 && type < static_cast<int>(ais.types().size())
                ? &ais.types()[static_cast<std::size_t>(type)]
                : nullptr;
    state_ = type_ != nullptr ? type_->state : 0;
    pc_ = type_ != nullptr && type_->script_va ? *type_->script_va : 0;
    one_shot_walker_ =
        state_ == 7 && pc_ != 0 && !script_loops(ais, pc_);
}

const std::map<std::uint32_t, AisOp>& AisBrain::ops() const {
    return ops_ != nullptr ? *ops_ : ais_->ops();
}

const std::map<std::uint32_t, AisAnimBlock>& AisBrain::anims() const {
    return anims_ != nullptr ? *anims_ : ais_->anims();
}

const std::vector<AisFrameEvent>& AisBrain::events() const {
    static const std::vector<AisFrameEvent> empty;
    if (events_ != nullptr) {
        return *events_;
    }
    return type_ != nullptr ? type_->events : empty;
}

int AisBrain::var(int offset, int fallback) const {
    const auto at = vars_.find(offset);
    return at != vars_.end() ? at->second : fallback;
}

bool AisBrain::has_var(int offset) const {
    return vars_.find(offset) != vars_.end();
}

void AisBrain::set_var(int offset, int value) { vars_[offset] = value; }

bool AisBrain::script_loops(const formats::AisData& ais,
                            std::uint32_t start) {
    std::set<std::uint32_t> seen;
    std::vector<std::uint32_t> todo;
    todo.push_back(start);
    while (!todo.empty()) {
        const std::uint32_t pc = todo.back();
        todo.pop_back();
        if (!seen.insert(pc).second) {
            continue;
        }
        const auto at = ais.ops().find(pc);
        if (at == ais.ops().end()) {
            continue;
        }
        const AisOp& op = at->second;
        switch (op.kind) {
            case AisOpKind::End:
                continue;
            case AisOpKind::Goto:
                todo.push_back(op.target);
                continue;
            case AisOpKind::If:
                todo.push_back(op.target);
                break;
            case AisOpKind::Anim: {
                const auto block = ais.anims().find(op.anim_va);
                if (block != ais.anims().end() &&
                    (block->second.flags & AisAnimBlock::loop) != 0) {
                    return true;
                }
                break;
            }
            default:
                break;
        }
        todo.push_back(op.next());
    }
    return false;
}

void AisBrain::play_anim(std::uint32_t va) {
    if (va == anim_va_ && (anim_flags_ & AisAnimBlock::loop) != 0) {
        return;
    }

    anim_va_ = va;
    ++anim_starts_;
    const auto at = anims().find(va);
    if (at == anims().end() || at->second.frames.empty()) {
        anim_ = nullptr;
        anim_flags_ = 0;
        return;
    }

    anim_ = &at->second;
    anim_flags_ = anim_->flags;
    step_bits_ = anim_->flags;
    cursor_ = 0.0f;
    set_frame(anim_->frames[0].frame);
}

void AisBrain::set_frame(int f) {
    if (f == frame_) {
        return;
    }

    frame_ = f;
    frame_changed_ = true;
    for (const AisFrameEvent& event : events()) {
        if (event.frame == f) {
            sounds_.push_back(event.sound);
            sources_.push_back(AisSoundSource::Frame);
        }
    }
}

void AisBrain::step_anim(float dt) {
    if (anim_ == nullptr || anim_->fps() <= 0 || freeze_anim_) {
        return;
    }

    const int n = static_cast<int>(anim_->frames.size());
    if (n == 1) {
        step_bits_ = anim_->flags | anim_->frames[0].flags;
        set_frame(anim_->frames[0].frame);
        return;
    }

    const int before = std::clamp(static_cast<int>(cursor_), 0, n - 1);
    cursor_ += static_cast<float>(anim_->fps()) * dt;
    anim_flags_ &= ~anim_wrapped;
    if (cursor_ >= static_cast<float>(n)) {
        if ((anim_flags_ & AisAnimBlock::one_shot) != 0) {
            cursor_ = static_cast<float>(n - 1);
            anim_flags_ |= anim_done;
        } else {
            cursor_ = std::fmod(cursor_, static_cast<float>(n));
            anim_flags_ |= anim_wrapped;
        }
    }

    // The stepper's BX (0x136470): the block's flags, every entry's flags
    // passed on the way and the one shown, wrapped and ended bits.
    const int index = std::clamp(static_cast<int>(cursor_), 0, n - 1);
    step_bits_ = anim_flags_;
    for (int i = before; i != index;) {
        i = (i + 1) % n;
        step_bits_ |= anim_->frames[static_cast<std::size_t>(i)].flags;
    }
    step_bits_ |= anim_->frames[static_cast<std::size_t>(index)].flags;
    set_frame(anim_->frames[static_cast<std::size_t>(index)].frame);
}

bool AisBrain::script_frame() const {
    // A walker's or hover's VM runs on a frame whose stepper bits hold 1:
    // a flagged entry shown or passed, or a one-shot ended (0x13c614,
    // 0x13755f); others every frame (the HK, 0x13cd27).
    return (state_ != 6 && state_ != 7) || anim_ == nullptr ||
           (step_bits_ & stepper_run) != 0;
}

int AisBrain::predicate(AisPredicate p, int arg,
                        const AisSenses& senses) {
    switch (p) {
        // DOS 0x12a6b8 returns 1 while the "perceived" flag is CLEAR.
        case AisPredicate::See:
            return senses.see ? 0 : 1;
        case AisPredicate::Distance:
            return static_cast<int>(std::min(
                senses.distance, static_cast<float>(INT_MAX / 2)));
        case AisPredicate::Bearing:
            return senses.bearing & 0x7FF;
        case AisPredicate::BearingAbs:
            return std::min(senses.bearing & 0x7FF,
                            2048 - (senses.bearing & 0x7FF));
        case AisPredicate::Random:
            return senses.rand ? *senses.rand : rng_->next(1024);
        case AisPredicate::AngleToPlayer:
            return senses.angle & 0x7FF;
        case AisPredicate::AnimFlags:
            return anim_flags_ & arg;
        case AisPredicate::Flags:
            return (senses.blocked ? flag_blocked : 0) & arg;
        case AisPredicate::Unknown:
        default:
            return 0;
    }
}

bool AisBrain::waits_on_block() const {
    return one_shot_walker_ && anim_ != nullptr &&
           (anim_flags_ & AisAnimBlock::one_shot) != 0 &&
           (anim_flags_ & anim_done) == 0;
}

void AisBrain::update(float dt, const AisSenses& senses, AnimStep step,
                      ScriptClock clock) {
    sounds_.clear();
    sources_.clear();
    frame_changed_ = false;
    if (step == AnimStep::Run) {
        step_anim(dt);
    }

    script_acc_ += dt;
    clock_ = clock;
    bool due = dt <= 0.0f;
    switch (clock) {
        case ScriptClock::DosFrame: due = due || script_frame(); break;
        case ScriptClock::NoFrame: break;
        case ScriptClock::Fixed:
        default: due = due || script_acc_ >= 1.0f / script_hz; break;
    }
    if (pc_ != 0 && due && !waits_on_block()) {
        const float elapsed = script_acc_;
        script_acc_ = 0.0f;
        run_script(elapsed, senses);
    }

    if (step == AnimStep::Run) {
        return;
    }

    // Held: a block the script started shows its first frame, silently.
    for (std::size_t i = sounds_.size(); i-- > 0;) {
        if (sources_[i] == AisSoundSource::Frame) {
            sounds_.erase(sounds_.begin() + static_cast<std::ptrdiff_t>(i));
            sources_.erase(sources_.begin() + static_cast<std::ptrdiff_t>(i));
        }
    }
}

void AisBrain::run_script(float dt, const AisSenses& senses) {
    if (pc_ == 0) {
        return;
    }

    if (wait_left_ > 0.0f) {
        wait_left_ -= dt;
        if (wait_left_ > 0.0f) {
            return;
        }

        freeze_anim_ = false;
        if (clock_ != ScriptClock::Fixed) {
            return;  // 0x12aa00 only counts down; the ops run next frame
        }
    }

    for (int i = 0; i < max_ops_per_tick; ++i) {
        const auto at = ops().find(pc_);
        if (at == ops().end() || at->second.kind == AisOpKind::End) {
            pc_ = 0;
            return;
        }

        const AisOp& op = at->second;
        switch (op.kind) {
            case AisOpKind::If: {
                const int value = predicate(op.predicate, op.b, senses);
                bool jump = false;
                switch (op.compare) {
                    case AisCompare::Le:
                        jump = value <= op.b;
                        break;
                    case AisCompare::Lt:
                        jump = value < op.b;
                        break;
                    case AisCompare::Gt:
                        jump = value > op.b;
                        break;
                    case AisCompare::Eq0:
                        jump = value == 0;
                        break;
                    case AisCompare::Ne0:
                        jump = value != 0;
                        break;
                    case AisCompare::None:
                    default:
                        break;
                }
                pc_ = jump ? op.target : op.next();
                break;
            }
            case AisOpKind::Goto:
                pc_ = op.target;
                break;
            case AisOpKind::Sound:
                sounds_.push_back(op.a);
                sources_.push_back(AisSoundSource::Script);
                pc_ = op.next();
                break;
            case AisOpKind::Wait:
                wait_left_ = static_cast<float>(op.a) * tick;
                freeze_anim_ = op.c != 0;
                pc_ = op.next();
                return;
            case AisOpKind::Anim:
                play_anim(op.anim_va);
                pc_ = op.next();
                return;
            case AisOpKind::Set:
                vars_[op.a] = op.b;
                pc_ = op.next();
                return;
            case AisOpKind::Add: {
                const auto found = vars_.find(op.a);
                const int current = found != vars_.end() ? found->second : 0;
                vars_[op.a] = current + op.b;
                pc_ = op.next();
                return;
            }
            case AisOpKind::SetFn:
                vars_[op.a] = predicate(op.predicate, 0, senses);
                pc_ = op.next();
                return;
            case AisOpKind::End:
                pc_ = 0;
                return;
            default:
                pc_ = op.next();
                return;
        }
    }
}

}  // namespace skynet::enemies
