#pragma once

// The phases a frame build reads by reference (the session's game, the map,
// the deathmatch, the mods' content), each with a counter. A frame carries the
// counters it was caught under; built under others, it read a phase that was
// freed or replaced without waiting for the frame build.
//
//   sim:    capture(S, epochs) ── change: drain, bump ── capture(S', epochs')
//   build:        build(S): S.epochs == now()?

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <utility>

#include "retroeng/core/phase_ref.h"

namespace skynet::app {

/// What a change frees or replaces. View: only what a frame is drawn with
/// (the look, the settings, the automap, a loading screen); no phase goes.
enum class WorldChange : std::uint8_t {
    Session,
    Map,
    Dm,
    Mods,
    View,
};

/// The phases' counters as one frame saw them.
struct WorldEpochs {
    std::uint64_t session = 0;
    std::uint64_t map = 0;
    std::uint64_t dm = 0;
    std::uint64_t mods = 0;

    bool operator==(const WorldEpochs& other) const {
        return session == other.session && map == other.map &&
               dm == other.dm && mods == other.mods;
    }
    bool operator!=(const WorldEpochs& other) const {
        return !(*this == other);
    }
};

/// The live counters: bumped on the simulation's thread, read on the frame
/// build's.
class WorldGate {
public:
    WorldGate() = default;
    /// `drain`: waits until no frame is being built (null: nothing to wait
    /// for).
    explicit WorldGate(std::function<void()> drain)
        : drain_(std::move(drain)) {}

    /// The one free point: drains the frame build, then moves `what`'s epoch
    /// (a new game moves every phase's). The caller frees after it returns.
    void change(WorldChange what) {
        if (drain_) {
            drain_();
        }

        if (what == WorldChange::View) {
            return;
        }
        if (what != WorldChange::Session) {
            bump(what);
            return;
        }
        for (const WorldChange phase : {WorldChange::Session, WorldChange::Map,
                                        WorldChange::Dm, WorldChange::Mods}) {
            bump(phase);
        }
    }

    /// The phase's clock, for PhaseRefs into its immutable data.
    const retroeng::PhaseClock& clock(WorldChange phase) const {
        return epochs_[static_cast<std::size_t>(phase)];
    }

    WorldEpochs now() const {
        return WorldEpochs{read(WorldChange::Session), read(WorldChange::Map),
                           read(WorldChange::Dm), read(WorldChange::Mods)};
    }

private:
    static constexpr std::size_t phase_count = 4;

    void bump(WorldChange phase) {
        epochs_[static_cast<std::size_t>(phase)].bump();
    }

    std::uint64_t read(WorldChange phase) const {
        return epochs_[static_cast<std::size_t>(phase)].now();
    }

    std::function<void()> drain_;
    std::array<retroeng::PhaseClock, phase_count> epochs_{};
};

}  // namespace skynet::app
