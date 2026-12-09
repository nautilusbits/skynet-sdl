#pragma once

// Port of MeltySynth 2.4.1 (C#, MIT, Copyright (C) 2021 Nobuaki Tanaka;
// THIRD-PARTY-NOTICES.txt): Voice and its parts (Oscillator, VolumeEnvelope,
// ModulationEnvelope, Lfo, BiQuadFilter), one sounding note.
//
//   Oscillator (sample, pitch) --> BiQuadFilter (low pass) --> block
//        ^ vibrato / mod LFO, mod envelope          gain <-- volume envelope
//
// Same float / double arithmetic, in the same order, as the C# code.

#include <cstdint>
#include <vector>

#include "audio/meltysynth/channel.h"
#include "audio/meltysynth/sound_font.h"

namespace skynet::audio::meltysynth {

/// What a voice needs of its synthesizer.
struct VoiceClock {
    int sample_rate = 0;
    int block_size = 0;
};

class Oscillator {
public:
    explicit Oscillator(VoiceClock clock) : clock_(clock) {}

    void start(const std::vector<std::int16_t>& data, const RegionPair& r);
    void release();
    /// Fills a block at `pitch` (keys); false once a sample has ended.
    /// Throws std::runtime_error on a read off the sample data (the C#
    /// IndexOutOfRangeException), which a bad loop can cause.
    bool process(float* block, float pitch);

private:
    bool fill_no_loop(float* block, std::int64_t step);
    bool fill_loop(float* block, std::int64_t step);
    float at(std::int64_t index1, std::int64_t index2, std::int64_t frac) const;

    VoiceClock clock_;
    const std::vector<std::int16_t>* data_ = nullptr;
    LoopMode loop_mode_ = LoopMode::NoLoop;
    int end_ = 0;
    int start_loop_ = 0;
    int end_loop_ = 0;
    int root_key_ = 0;
    float tune_ = 0.0f;
    float pitch_scale_ = 0.0f;
    float rate_ratio_ = 0.0f;
    bool looping_ = false;
    /// Fixed point, 24 fraction bits.
    std::int64_t position_ = 0;
};

enum class EnvStage { Delay, Attack, Hold, Decay, Release };

class VolumeEnvelope {
public:
    explicit VolumeEnvelope(VoiceClock clock) : clock_(clock) {}

    void start(const RegionPair& r, int key);
    void release();
    /// One block on; false once inaudible.
    bool process() { return process(clock_.block_size); }
    float value() const { return value_; }
    float priority() const { return priority_; }

private:
    bool process(int samples);

    VoiceClock clock_;
    double attack_slope_ = 0.0;
    double decay_slope_ = 0.0;
    double release_slope_ = 0.0;
    double attack_start_ = 0.0;
    double hold_start_ = 0.0;
    double decay_start_ = 0.0;
    double release_start_ = 0.0;
    float sustain_level_ = 0.0f;
    float release_level_ = 0.0f;
    int processed_ = 0;
    EnvStage stage_ = EnvStage::Delay;
    float value_ = 0.0f;
    float priority_ = 0.0f;
};

class ModulationEnvelope {
public:
    explicit ModulationEnvelope(VoiceClock clock) : clock_(clock) {}

    void start(const RegionPair& r, int key, int velocity);
    void release();
    bool process() { return process(clock_.block_size); }
    float value() const { return value_; }

private:
    bool process(int samples);

    VoiceClock clock_;
    double attack_slope_ = 0.0;
    double decay_slope_ = 0.0;
    double release_slope_ = 0.0;
    double attack_start_ = 0.0;
    double hold_start_ = 0.0;
    double decay_start_ = 0.0;
    double decay_end_ = 0.0;
    double release_end_ = 0.0;
    float sustain_level_ = 0.0f;
    float release_level_ = 0.0f;
    int processed_ = 0;
    EnvStage stage_ = EnvStage::Delay;
    float value_ = 0.0f;
};

/// A triangle LFO.
class Lfo {
public:
    explicit Lfo(VoiceClock clock) : clock_(clock) {}

    void start(float delay, float frequency);
    void process();
    float value() const { return value_; }

private:
    VoiceClock clock_;
    bool active_ = false;
    double delay_ = 0.0;
    double period_ = 0.0;
    int processed_ = 0;
    float value_ = 0.0f;
};

class BiQuadFilter {
public:
    explicit BiQuadFilter(VoiceClock clock) : clock_(clock) {}

    void clear();
    void set_low_pass(float cutoff, float resonance);
    void process(float* block);

private:
    VoiceClock clock_;
    bool active_ = false;
    float a0_ = 0.0f;
    float a1_ = 0.0f;
    float a2_ = 0.0f;
    float a3_ = 0.0f;
    float a4_ = 0.0f;
    float x1_ = 0.0f;
    float x2_ = 0.0f;
    float y1_ = 0.0f;
    float y2_ = 0.0f;
};

class Voice {
public:
    Voice(VoiceClock clock, int min_duration);

    void start(const std::vector<std::int16_t>& wave, const RegionPair& r,
               int channel, int key, int velocity);
    /// Note off: releases at the next block (after the hold pedal).
    void end();
    /// Silences at once.
    void kill() { note_gain_ = 0.0f; }
    /// Renders the next block; false once the voice is done.
    bool process(const Channel& channel);

    float priority() const;
    const float* block() const { return block_.data(); }
    float previous_left() const { return previous_left_; }
    float previous_right() const { return previous_right_; }
    float current_left() const { return current_left_; }
    float current_right() const { return current_right_; }
    float previous_reverb() const { return previous_reverb_; }
    float previous_chorus() const { return previous_chorus_; }
    float current_reverb() const { return current_reverb_; }
    float current_chorus() const { return current_chorus_; }
    int exclusive_class() const { return exclusive_class_; }
    int channel() const { return channel_; }
    int key() const { return key_; }
    int length() const { return length_; }

private:
    enum class State { Playing, ReleaseRequested, Released };

    void release_if_due(const Channel& channel);

    VoiceClock clock_;
    int min_duration_;
    VolumeEnvelope vol_env_;
    ModulationEnvelope mod_env_;
    Lfo vib_lfo_;
    Lfo mod_lfo_;
    Oscillator oscillator_;
    BiQuadFilter filter_;
    std::vector<float> block_;

    // The previous block's gains: a big step is smoothed over the block (the
    // synthesizer's write_block) to avoid a pop.
    float previous_left_ = 0.0f;
    float previous_right_ = 0.0f;
    float current_left_ = 0.0f;
    float current_right_ = 0.0f;
    float previous_reverb_ = 0.0f;
    float previous_chorus_ = 0.0f;
    float current_reverb_ = 0.0f;
    float current_chorus_ = 0.0f;

    int exclusive_class_ = 0;
    int channel_ = 0;
    int key_ = 0;
    int velocity_ = 0;
    float note_gain_ = 0.0f;
    float cutoff_ = 0.0f;
    float resonance_ = 0.0f;
    float vib_lfo_to_pitch_ = 0.0f;
    float mod_lfo_to_pitch_ = 0.0f;
    float mod_env_to_pitch_ = 0.0f;
    int mod_lfo_to_cutoff_ = 0;
    int mod_env_to_cutoff_ = 0;
    bool dynamic_cutoff_ = false;
    float mod_lfo_to_volume_ = 0.0f;
    bool dynamic_volume_ = false;
    float instrument_pan_ = 0.0f;
    float instrument_reverb_ = 0.0f;
    float instrument_chorus_ = 0.0f;
    // A fast cutoff change can pop: it moves at most x2 per block.
    float smoothed_cutoff_ = 0.0f;
    State state_ = State::Playing;
    int length_ = 0;
};

}  // namespace skynet::audio::meltysynth
