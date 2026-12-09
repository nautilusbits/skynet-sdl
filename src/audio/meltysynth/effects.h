#pragma once

// Port of MeltySynth 2.4.1 (C#, MIT, Copyright (C) 2021 Nobuaki Tanaka;
// THIRD-PARTY-NOTICES.txt): Reverb (Freeverb, public domain, by Jezar at
// Dreampoint) and Chorus, the synthesizer's send effects.
//
//   reverb in --> 8 combs (parallel) --> 4 all-passes (series) --> L / R
//   chorus L/R --> delay line read at a sine-swept delay --> L / R

#include <array>
#include <cstddef>
#include <vector>

namespace skynet::audio::meltysynth {

class Reverb {
public:
    explicit Reverb(int sample_rate);

    /// `count` samples of mono input to left / right.
    void process(const float* input, float* left, float* right,
                 std::size_t count);
    void mute();
    float input_gain() const { return gain_; }

private:
    class Comb {
    public:
        explicit Comb(int size) : buffer_(static_cast<std::size_t>(size)) {}
        void process(const float* input, float* output, std::size_t count);
        void mute();
        void set_feedback(float v) { feedback_ = v; }
        void set_damp(float v) {
            damp1_ = v;
            damp2_ = 1.0f - v;
        }

    private:
        std::vector<float> buffer_;
        std::size_t index_ = 0;
        float store_ = 0.0f;
        float feedback_ = 0.0f;
        float damp1_ = 0.0f;
        float damp2_ = 0.0f;
    };

    class AllPass {
    public:
        explicit AllPass(int size) : buffer_(static_cast<std::size_t>(size)) {}
        void process(float* block, std::size_t count);
        void mute();
        void set_feedback(float v) { feedback_ = v; }

    private:
        std::vector<float> buffer_;
        std::size_t index_ = 0;
        float feedback_ = 0.0f;
    };

    void update();

    std::vector<Comb> combs_left_;
    std::vector<Comb> combs_right_;
    std::vector<AllPass> passes_left_;
    std::vector<AllPass> passes_right_;
    float gain_ = 0.0f;
    float room_ = 0.0f;
    float damp_ = 0.0f;
    float wet_ = 0.0f;
    float wet1_ = 0.0f;
    float wet2_ = 0.0f;
    float width_ = 0.0f;
};

class Chorus {
public:
    /// Delay and depth in seconds, the sweep in Hz.
    Chorus(int sample_rate, double delay, double depth, double frequency);

    void process(const float* in_left, const float* in_right, float* out_left,
                 float* out_right, std::size_t count);
    void mute();

private:
    /// One side's delayed sample at the table's `index`, then `index` on.
    float tap(const std::vector<float>& buffer, std::size_t& index) const;

    std::vector<float> buffer_left_;
    std::vector<float> buffer_right_;
    std::vector<float> delays_;
    std::size_t position_ = 0;
    std::size_t index_left_ = 0;
    std::size_t index_right_ = 0;
};

}  // namespace skynet::audio::meltysynth
