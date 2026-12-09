#pragma once

// Port of SkyNet.Game/Audio/SoundEvent.cs: what a SoundBank reports about one
// request it took, for a trace (SoundBank::trace).

#include <optional>
#include <string>

#include "retroeng/core/math.h"

namespace skynet::audio {

/// What a SoundEvent reports.
enum class SoundEventKind {
    /// A one-shot without a place.
    Play2D,
    /// A one-shot at a place.
    Play3D,
    /// A looping sound at a place was set up (it plays while the listener is
    /// near).
    LoopStart,
    /// That loop was stopped for good.
    LoopStop,
    /// The ambient bed started.
    Ambient,
};

/// One request the SoundBank took: the sound's file, its DOS id (-1 when asked
/// by name), where (nullopt for 2D) and the gain asked for before any distance
/// fade. Reported whether or not a voice was free; `played` says whether one
/// started.
struct SoundEvent {
    SoundEventKind kind = SoundEventKind::Play2D;
    std::string name;
    int id = -1;
    std::optional<retroeng::Vec3> position;
    float gain = 0.0f;
    bool played = false;

    /// "Play3D EXPLO1.RAW #33 at (1,2,3) gain 0.5".
    std::string to_string() const;
};

}  // namespace skynet::audio
