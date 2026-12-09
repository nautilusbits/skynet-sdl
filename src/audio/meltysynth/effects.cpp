// Port of MeltySynth 2.4.1 (C#, MIT, Copyright (C) 2021 Nobuaki Tanaka;
// THIRD-PARTY-NOTICES.txt): Reverb (Freeverb, public domain, by Jezar at
// Dreampoint) and Chorus.

#include "audio/meltysynth/effects.h"

#include <algorithm>
#include <cmath>

#include "audio/meltysynth/sf_math.h"

namespace skynet::audio::meltysynth {

namespace {

constexpr float fixed_gain = 0.015f;
constexpr float scale_wet = 3.0f;
constexpr float scale_damp = 0.4f;
constexpr float scale_room = 0.28f;
constexpr float offset_room = 0.7f;
constexpr float initial_room = 0.5f;
constexpr float initial_damp = 0.5f;
constexpr float initial_wet = 1.0f / scale_wet;
constexpr float initial_width = 1.0f;
constexpr float pass_feedback = 0.5f;
constexpr int stereo_spread = 23;
/// Freeverb's tunings, in samples at 44.1 kHz.
constexpr int freeverb_rate = 44100;
constexpr std::array<int, 8> comb_tunings = {1116, 1188, 1277, 1356,
                                             1422, 1491, 1557, 1617};
constexpr std::array<int, 4> pass_tunings = {556, 441, 341, 225};
/// Under this a delay line's sample is taken as 0 (no denormals).
constexpr float denormal = 1.0e-6f;

int scale_tuning(int sample_rate, int tuning) {
    return to_i32(std::nearbyint(static_cast<double>(sample_rate) /
                                 freeverb_rate * tuning));
}

float flush(float v) { return std::fabs(v) < denormal ? 0.0f : v; }

}  // namespace

Reverb::Reverb(int sample_rate) {
    for (int tuning : comb_tunings) {
        combs_left_.emplace_back(scale_tuning(sample_rate, tuning));
        combs_right_.emplace_back(
            scale_tuning(sample_rate, tuning + stereo_spread));
    }
    for (int tuning : pass_tunings) {
        passes_left_.emplace_back(scale_tuning(sample_rate, tuning));
        passes_right_.emplace_back(
            scale_tuning(sample_rate, tuning + stereo_spread));
    }
    for (AllPass& p : passes_left_) {
        p.set_feedback(pass_feedback);
    }
    for (AllPass& p : passes_right_) {
        p.set_feedback(pass_feedback);
    }

    wet_ = initial_wet * scale_wet;
    room_ = (initial_room * scale_room) + offset_room;
    damp_ = initial_damp * scale_damp;
    width_ = initial_width;
    update();
}

void Reverb::update() {
    wet1_ = wet_ * (width_ / 2.0f + 0.5f);
    wet2_ = wet_ * ((1.0f - width_) / 2.0f);
    gain_ = fixed_gain;
    for (Comb& c : combs_left_) {
        c.set_feedback(room_);
        c.set_damp(damp_);
    }
    for (Comb& c : combs_right_) {
        c.set_feedback(room_);
        c.set_damp(damp_);
    }
}

void Reverb::process(const float* input, float* left, float* right,
                     std::size_t count) {
    std::fill(left, left + count, 0.0f);
    std::fill(right, right + count, 0.0f);

    for (Comb& c : combs_left_) {
        c.process(input, left, count);
    }
    for (AllPass& p : passes_left_) {
        p.process(left, count);
    }
    for (Comb& c : combs_right_) {
        c.process(input, right, count);
    }
    for (AllPass& p : passes_right_) {
        p.process(right, count);
    }

    // The default settings skip this.
    if (!(1.0f - wet1_ > 1.0e-3 || wet2_ > 1.0e-3)) {
        return;
    }
    for (std::size_t t = 0; t < count; ++t) {
        const float l = left[t];
        const float r = right[t];
        left[t] = l * wet1_ + r * wet2_;
        right[t] = r * wet1_ + l * wet2_;
    }
}

void Reverb::mute() {
    for (Comb& c : combs_left_) {
        c.mute();
    }
    for (Comb& c : combs_right_) {
        c.mute();
    }
    for (AllPass& p : passes_left_) {
        p.mute();
    }
    for (AllPass& p : passes_right_) {
        p.mute();
    }
}

void Reverb::Comb::mute() {
    std::fill(buffer_.begin(), buffer_.end(), 0.0f);
    store_ = 0.0f;
}

void Reverb::Comb::process(const float* input, float* output,
                           std::size_t count) {
    std::size_t done = 0;
    while (done < count) {
        if (index_ == buffer_.size()) {
            index_ = 0;
        }

        const std::size_t run = std::min(buffer_.size() - index_, count - done);
        for (std::size_t t = 0; t < run; ++t) {
            const std::size_t at = index_ + t;
            const float in = input[done + t];
            const float out = flush(buffer_[at]);
            store_ = flush((out * damp2_) + (store_ * damp1_));
            buffer_[at] = in + (store_ * feedback_);
            output[done + t] += out;
        }

        index_ += run;
        done += run;
    }
}

void Reverb::AllPass::mute() {
    std::fill(buffer_.begin(), buffer_.end(), 0.0f);
}

void Reverb::AllPass::process(float* block, std::size_t count) {
    std::size_t done = 0;
    while (done < count) {
        if (index_ == buffer_.size()) {
            index_ = 0;
        }

        const std::size_t run = std::min(buffer_.size() - index_, count - done);
        for (std::size_t t = 0; t < run; ++t) {
            const std::size_t at = index_ + t;
            const float in = block[done + t];
            const float out = flush(buffer_[at]);
            block[done + t] = out - in;
            buffer_[at] = in + (out * feedback_);
        }

        index_ += run;
        done += run;
    }
}

Chorus::Chorus(int sample_rate, double delay, double depth, double frequency)
    : buffer_left_(static_cast<std::size_t>(
          to_i32(sample_rate * (delay + depth)) + 2)),
      buffer_right_(buffer_left_.size()),
      delays_(static_cast<std::size_t>(
          to_i32(std::nearbyint(sample_rate / frequency)))) {
    const auto length = static_cast<double>(delays_.size());
    for (std::size_t t = 0; t < delays_.size(); ++t) {
        const double phase = 2 * pi_d * static_cast<double>(t) / length;
        delays_[t] = static_cast<float>(sample_rate *
                                        (delay + depth * std::sin(phase)));
    }
    index_right_ = delays_.size() / 4;
}

float Chorus::tap(const std::vector<float>& buffer, std::size_t& index) const {
    double position = static_cast<double>(position_) -
                      static_cast<double>(delays_[index]);
    if (position < 0.0) {
        position += static_cast<double>(buffer.size());
    }

    const int index1 = to_i32(position);
    std::size_t index2 = static_cast<std::size_t>(index1) + 1;
    if (index2 == buffer.size()) {
        index2 = 0;
    }

    const auto first = static_cast<std::size_t>(index1);
    const auto x1 = static_cast<double>(buffer[first]);
    const auto x2 = static_cast<double>(buffer[index2]);
    const double a = position - index1;

    ++index;
    if (index == delays_.size()) {
        index = 0;
    }
    return static_cast<float>(x1 + a * (x2 - x1));
}

void Chorus::process(const float* in_left, const float* in_right,
                     float* out_left, float* out_right, std::size_t count) {
    for (std::size_t t = 0; t < count; ++t) {
        out_left[t] = tap(buffer_left_, index_left_);
        out_right[t] = tap(buffer_right_, index_right_);

        buffer_left_[position_] = in_left[t];
        buffer_right_[position_] = in_right[t];
        ++position_;
        if (position_ == buffer_left_.size()) {
            position_ = 0;
        }
    }
}

void Chorus::mute() {
    std::fill(buffer_left_.begin(), buffer_left_.end(), 0.0f);
    std::fill(buffer_right_.begin(), buffer_right_.end(), 0.0f);
}

}  // namespace skynet::audio::meltysynth
