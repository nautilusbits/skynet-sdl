#pragma once

// Port of SkyNet.Game/Audio/MusicSynth.cs: GAMEPLAY's MUSIC (issue #70), the
// port's own synth (MidiSynth) or a user .sf2 (SoundFontSynth), and the
// interface MusicPlayer renders songs with.

#include <cstddef>

#include "formats/hmi_file.h"

namespace skynet::audio {

enum class MusicSynth { Original, SoundFont };

/// A synth MusicPlayer renders songs with.
class MusicSynthesizer {
public:
    virtual ~MusicSynthesizer() = default;

    /// Whether the song starts again at its end.
    virtual bool loop() const = 0;
    virtual void set_loop(bool value) = 0;

    /// Starts a song from its beginning.
    virtual void play(const formats::HmiFile& song) = 0;

    /// Renders interleaved stereo frames into `stereo` (overwritten);
    /// `float_count` floats, so frames = count / 2.
    virtual void render(float* stereo, std::size_t float_count) = 0;
};

}  // namespace skynet::audio
