#pragma once

// Port of SkyNet.Game/Audio/Instruments.cs: the Godot port's General-MIDI
// instrument set (midi_synth.gd), value for value — one additive wavetable per
// GM family (8 programs each) and a small drum kit. Samples are built at
// 22050 Hz and quantised to 16 bits as the port's AudioStreamWAV stores them.
// The noise generator is the same PCG32, so every sample is deterministic.

#include <utility>
#include <vector>

namespace skynet::audio {

/// One wavetable instrument: a mono sample at Instruments::rate, played back
/// pitched. A sustained sound loops [loop_begin, samples.size()); a one-shot
/// ends with its sample.
struct Instrument {
    /// The sample, already through 16-bit PCM.
    std::vector<float> samples;
    /// Where the loop starts, -1 for a one-shot.
    int loop_begin = -1;
    /// The pitch the sample sounds at; a note plays at note Hz / this.
    double hz = 1.0;
    /// Drums: always at the sample's own pitch.
    bool fixed = false;
    /// Seconds the voice takes to fade after its note-off.
    double release = 0.2;
    /// Added to the voice's volume.
    double gain_db = 0.0;
};

/// A GM family's tone: harmonics (number, amplitude), attack, decay, sustain
/// level (0 = one-shot), release, gain and soft clip.
struct ToneSpec {
    std::vector<std::pair<int, double>> harmonics;
    double attack = 0.0;
    double decay = 0.0;
    double sustain = 0.0;
    double release = 0.0;
    double gain_db = 0.0;
    double clip = 0.0;
    bool noise = false;
};

enum class DrumKind {
    Kick,
    Hit,
    Snare,
    Clap,
    Tom,
    Hat,
    Cymbal,
    Bell,
    Cowbell,
};

/// A GM drum note: its sample identity, kind and parameters.
struct DrumSpec {
    int id = 60;
    DrumKind kind = DrumKind::Hit;
    double gain_db = 0.0;
    double length = 0.3;
    double hz = 120.0;
};

class Instruments {
public:
    static constexpr int rate = 22050;
    /// The loop segment of a sustained tone: 0.2 s.
    static constexpr int loop_length = 4410;
    /// Whole periods in the loop segment: the base pitch is about 260 Hz.
    static constexpr int loop_periods = 52;
    /// Warm-up items 0-127 are programs, drum_base + note a drum note.
    static constexpr int drum_base = 128;

    /// The base pitch of every tone: a whole number of periods fits the loop.
    static double loop_hz() {
        return static_cast<double>(rate) * loop_periods / loop_length;
    }

    /// The family spec of a GM program (midi_synth.gd _family).
    static ToneSpec family(int program);

    /// The GM percussion map (midi_synth.gd _drum_spec).
    static DrumSpec drum(int note);

    /// A program's instrument.
    static Instrument build_program(int program);

    /// A drum note's instrument (fixed pitch, 0.05 s release).
    static Instrument build_drum(int note);

    /// Additive tone with an ADSR-shaped body; sustained sounds loop their last
    /// 0.2 s, one-shots decay to silence (midi_synth.gd _build_tone). Returns
    /// the samples and the loop start.
    static std::pair<std::vector<float>, int> build_tone(const ToneSpec& spec);

    /// The drum kit (midi_synth.gd _build_drum).
    static std::vector<float> build_drum_samples(const DrumSpec& spec);
};

}  // namespace skynet::audio
