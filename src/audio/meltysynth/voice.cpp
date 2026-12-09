// Port of MeltySynth 2.4.1 (C#, MIT, Copyright (C) 2021 Nobuaki Tanaka;
// THIRD-PARTY-NOTICES.txt): Voice, Oscillator, VolumeEnvelope,
// ModulationEnvelope, Lfo, BiQuadFilter and RegionEx's starts.

#include "audio/meltysynth/voice.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>

#include "audio/meltysynth/sf_math.h"

namespace skynet::audio::meltysynth {

namespace {

constexpr int frac_bits = 24;
constexpr std::int64_t frac_unit = std::int64_t{1} << frac_bits;
constexpr float fp_to_sample = 1.0f / static_cast<float>(32768 * frac_unit);
/// ln(0.001) per decay time: the envelope's exponential slope.
constexpr double decay_rate = -9.226;
/// Samples a step may advance at most (2^10, ten octaves up): past it the
/// fixed-point step would only overflow.
constexpr float max_pitch_ratio = 1024.0f;
/// A release under 10 ms pops: it is held to 10 ms.
constexpr float min_release = 0.01f;
// Bounds (centibels) for the generators that would make a gain infinite
// past them: SF2 2.04's for Q and the LFO, +-1440 for the attenuation, as
// GM banks lower it below 0 (GeneralUser GS to -69, FluidR3 to -214).
constexpr int max_attenuation = 1440;
constexpr int max_filter_q = 960;
constexpr int max_lfo_volume = 960;

/// Wrapping 64-bit addition (C# unchecked long).
std::int64_t add_wrap64(std::int64_t a, std::int64_t b) {
    return static_cast<std::int64_t>(static_cast<std::uint64_t>(a) +
                                     static_cast<std::uint64_t>(b));
}

}  // namespace

// ---- Oscillator -------------------------------------------------------------

void Oscillator::start(const std::vector<std::int16_t>& data,
                       const RegionPair& r) {
    const InstrumentRegion& region = r.instrument();
    data_ = &data;
    loop_mode_ = region.loop_mode();
    end_ = region.sample_end();
    start_loop_ = region.sample_start_loop();
    end_loop_ = region.sample_end_loop();
    root_key_ = region.root_key();

    const int coarse_tune = r.sum(Gen::CoarseTune);
    const int fine_tune = r.fine_tune();
    const int scale_tuning = r.sum(Gen::ScaleTuning);
    tune_ = static_cast<float>(coarse_tune) +
            0.01f * static_cast<float>(fine_tune);
    pitch_scale_ = 0.01f * static_cast<float>(scale_tuning);
    rate_ratio_ = static_cast<float>(region.sample().sample_rate) /
                  static_cast<float>(clock_.sample_rate);
    // A loop of no length plays as none (C# ran off the samples).
    looping_ = loop_mode_ != LoopMode::NoLoop && end_loop_ - start_loop_ > 0;
    position_ = static_cast<std::int64_t>(region.sample_start()) * frac_unit;
}

void Oscillator::release() {
    if (loop_mode_ == LoopMode::LoopUntilNoteOff) {
        looping_ = false;
    }
}

bool Oscillator::process(float* block, float pitch) {
    const float change =
        pitch_scale_ * (pitch - static_cast<float>(root_key_)) + tune_;
    const float ratio =
        std::min(rate_ratio_ * std::pow(2.0f, change / 12), max_pitch_ratio);
    const std::int64_t step =
        to_i64(static_cast<double>(frac_unit) * static_cast<double>(ratio));
    return looping_ ? fill_loop(block, step) : fill_no_loop(block, step);
}

float Oscillator::at(std::int64_t index1, std::int64_t index2,
                     std::int64_t frac) const {
    const auto size = static_cast<std::int64_t>(data_->size());
    if (index1 < 0 || index1 >= size || index2 < 0 || index2 >= size) {
        throw std::runtime_error("SoundFont: a sample read is out of range");
    }
    const int x1 = (*data_)[static_cast<std::size_t>(index1)];
    const int x2 = (*data_)[static_cast<std::size_t>(index2)];
    const std::int64_t fixed = x1 * frac_unit + frac * (x2 - x1);
    return fp_to_sample * static_cast<float>(fixed);
}

bool Oscillator::fill_no_loop(float* block, std::int64_t step) {
    for (int t = 0; t < clock_.block_size; ++t) {
        const std::int64_t index = position_ >> frac_bits;
        if (index >= end_) {
            if (t == 0) {
                return false;
            }
            for (int rest = t; rest < clock_.block_size; ++rest) {
                block[rest] = 0.0f;
            }
            return true;
        }

        block[t] = at(index, index + 1, position_ & (frac_unit - 1));
        position_ = add_wrap64(position_, step);
    }
    return true;
}

bool Oscillator::fill_loop(float* block, std::int64_t step) {
    const std::int64_t end_loop_fp =
        static_cast<std::int64_t>(end_loop_) * frac_unit;
    const auto loop_length = static_cast<std::int64_t>(end_loop_ - start_loop_);
    const std::int64_t loop_length_fp = loop_length * frac_unit;

    for (int t = 0; t < clock_.block_size; ++t) {
        // Back into the loop however far a step went past it (C# took one
        // loop length off, which a step longer than the loop outran).
        if (position_ >= end_loop_fp) {
            position_ = end_loop_fp - loop_length_fp +
                        (position_ - end_loop_fp) % loop_length_fp;
        }

        const std::int64_t index1 = position_ >> frac_bits;
        std::int64_t index2 = index1 + 1;
        if (index2 >= end_loop_) {
            index2 -= loop_length;
        }

        block[t] = at(index1, index2, position_ & (frac_unit - 1));
        position_ = add_wrap64(position_, step);
    }
    return true;
}

// ---- Envelopes --------------------------------------------------------------

void VolumeEnvelope::start(const RegionPair& r, int key) {
    const float delay = r.seconds(Gen::DelayVolumeEnvelope);
    const float attack = r.seconds(Gen::AttackVolumeEnvelope);
    const float hold =
        r.seconds(Gen::HoldVolumeEnvelope) *
        key_to_factor(r.sum(Gen::KeyNumberToVolumeEnvelopeHold), key);
    const float decay =
        r.seconds(Gen::DecayVolumeEnvelope) *
        key_to_factor(r.sum(Gen::KeyNumberToVolumeEnvelopeDecay), key);
    const float sustain = db_to_linear(-r.tenth(Gen::SustainVolumeEnvelope));
    const float release =
        max_f(r.seconds(Gen::ReleaseVolumeEnvelope), min_release);

    attack_slope_ = 1 / attack;
    decay_slope_ = decay_rate / decay;
    release_slope_ = decay_rate / release;
    attack_start_ = delay;
    hold_start_ = attack_start_ + attack;
    decay_start_ = hold_start_ + hold;
    release_start_ = 0;
    sustain_level_ = clamp_f(sustain, 0.0f, 1.0f);
    release_level_ = 0;
    processed_ = 0;
    stage_ = EnvStage::Delay;
    value_ = 0;
    process(0);
}

void VolumeEnvelope::release() {
    stage_ = EnvStage::Release;
    release_start_ = static_cast<double>(processed_) / clock_.sample_rate;
    release_level_ = value_;
}

/// The stage `now` is in, from `stage` on (delay, attack and hold end at
/// `ends`).
static EnvStage advance(EnvStage stage, double now, const double (&ends)[3]) {
    while (stage <= EnvStage::Hold) {
        if (now < ends[static_cast<int>(stage)]) {
            break;
        }
        stage = static_cast<EnvStage>(static_cast<int>(stage) + 1);
    }
    return stage;
}

bool VolumeEnvelope::process(int samples) {
    processed_ += samples;
    const double now = static_cast<double>(processed_) / clock_.sample_rate;
    const double ends[3] = {attack_start_, hold_start_, decay_start_};
    stage_ = advance(stage_, now, ends);

    switch (stage_) {
        case EnvStage::Delay:
            value_ = 0;
            priority_ = 4.0f + value_;
            return true;
        case EnvStage::Attack:
            value_ = static_cast<float>(attack_slope_ * (now - attack_start_));
            priority_ = 3.0f + value_;
            return true;
        case EnvStage::Hold:
            value_ = 1;
            priority_ = 2.0f + value_;
            return true;
        case EnvStage::Decay:
            value_ = max_f(static_cast<float>(exp_cutoff(
                               decay_slope_ * (now - decay_start_))),
                           sustain_level_);
            priority_ = 1.0f + value_;
            return value_ > non_audible;
        case EnvStage::Release:
            value_ = static_cast<float>(
                release_level_ *
                exp_cutoff(release_slope_ * (now - release_start_)));
            priority_ = value_;
            return value_ > non_audible;
    }
    return false;
}

void ModulationEnvelope::start(const RegionPair& r, int key, int velocity) {
    // As TinySoundFont does, the attack shortens with the velocity.
    const float delay = r.seconds(Gen::DelayModulationEnvelope);
    const float attack = r.seconds(Gen::AttackModulationEnvelope) *
                         (static_cast<float>(145 - velocity) / 144.0f);
    const float hold =
        r.seconds(Gen::HoldModulationEnvelope) *
        key_to_factor(r.sum(Gen::KeyNumberToModulationEnvelopeHold), key);
    const float decay =
        r.seconds(Gen::DecayModulationEnvelope) *
        key_to_factor(r.sum(Gen::KeyNumberToModulationEnvelopeDecay), key);
    const float sustain =
        1.0f - r.tenth(Gen::SustainModulationEnvelope) / 100.0f;
    const float release = r.seconds(Gen::ReleaseModulationEnvelope);

    attack_slope_ = 1 / attack;
    decay_slope_ = 1 / decay;
    release_slope_ = 1 / release;
    attack_start_ = delay;
    hold_start_ = attack_start_ + attack;
    decay_start_ = hold_start_ + hold;
    decay_end_ = decay_start_ + decay;
    release_end_ = release;
    sustain_level_ = clamp_f(sustain, 0.0f, 1.0f);
    release_level_ = 0;
    processed_ = 0;
    stage_ = EnvStage::Delay;
    value_ = 0;
    process(0);
}

void ModulationEnvelope::release() {
    stage_ = EnvStage::Release;
    release_end_ += static_cast<double>(processed_) / clock_.sample_rate;
    release_level_ = value_;
}

bool ModulationEnvelope::process(int samples) {
    processed_ += samples;
    const double now = static_cast<double>(processed_) / clock_.sample_rate;
    const double ends[3] = {attack_start_, hold_start_, decay_start_};
    stage_ = advance(stage_, now, ends);

    switch (stage_) {
        case EnvStage::Delay:
            value_ = 0;
            return true;
        case EnvStage::Attack:
            value_ = static_cast<float>(attack_slope_ * (now - attack_start_));
            return true;
        case EnvStage::Hold:
            value_ = 1;
            return true;
        case EnvStage::Decay:
            value_ = max_f(
                static_cast<float>(decay_slope_ * (decay_end_ - now)),
                sustain_level_);
            return value_ > non_audible;
        case EnvStage::Release:
            value_ = max_f(static_cast<float>(release_level_ * release_slope_ *
                                              (release_end_ - now)),
                           0.0f);
            return value_ > non_audible;
    }
    return false;
}

// ---- Lfo --------------------------------------------------------------------

void Lfo::start(float delay, float frequency) {
    value_ = 0;
    if (!(frequency > 1.0e-3)) {
        active_ = false;
        return;
    }

    active_ = true;
    delay_ = delay;
    period_ = 1.0 / frequency;
    processed_ = 0;
}

void Lfo::process() {
    if (!active_) {
        return;
    }

    processed_ += clock_.block_size;
    const double now = static_cast<double>(processed_) / clock_.sample_rate;
    if (now < delay_) {
        value_ = 0;
        return;
    }

    const double phase = std::fmod(now - delay_, period_) / period_;
    if (phase < 0.25) {
        value_ = static_cast<float>(4 * phase);
    } else if (phase < 0.75) {
        value_ = static_cast<float>(4 * (0.5 - phase));
    } else {
        value_ = static_cast<float>(4 * (phase - 1.0));
    }
}

// ---- BiQuadFilter -----------------------------------------------------------

void BiQuadFilter::clear() {
    x1_ = 0;
    x2_ = 0;
    y1_ = 0;
    y2_ = 0;
}

void BiQuadFilter::set_low_pass(float cutoff, float resonance) {
    static const float peak_offset = 1 - 1 / std::sqrt(2.0f);
    const float rate = static_cast<float>(clock_.sample_rate);
    if (!(cutoff < 0.499f * rate)) {
        active_ = false;
        return;
    }

    active_ = true;
    // The Q that makes the wanted resonance peak (within 3 %).
    const float q = resonance - peak_offset / (1 + 6 * (resonance - 1));
    const float w = 2 * pi_f * cutoff / rate;
    const float cosw = std::cos(w);
    const float alpha = std::sin(w) / (2 * q);

    const float b0 = (1 - cosw) / 2;
    const float b1 = 1 - cosw;
    const float b2 = (1 - cosw) / 2;
    const float a0 = 1 + alpha;
    const float a1 = -2 * cosw;
    const float a2 = 1 - alpha;
    a0_ = b0 / a0;
    a1_ = b1 / a0;
    a2_ = b2 / a0;
    a3_ = a1 / a0;
    a4_ = a2 / a0;
}

void BiQuadFilter::process(float* block) {
    const int n = clock_.block_size;
    if (!active_) {
        x2_ = block[n - 2];
        x1_ = block[n - 1];
        y2_ = x2_;
        y1_ = x1_;
        return;
    }

    for (int t = 0; t < n; ++t) {
        const float input = block[t];
        const float output =
            a0_ * input + a1_ * x1_ + a2_ * x2_ - a3_ * y1_ - a4_ * y2_;
        x2_ = x1_;
        x1_ = input;
        y2_ = y1_;
        y1_ = output;
        block[t] = output;
    }
}

// ---- Voice ------------------------------------------------------------------

Voice::Voice(VoiceClock clock, int min_duration)
    : clock_(clock),
      min_duration_(min_duration),
      vol_env_(clock),
      mod_env_(clock),
      vib_lfo_(clock),
      mod_lfo_(clock),
      oscillator_(clock),
      filter_(clock),
      block_(static_cast<std::size_t>(clock.block_size)) {}

void Voice::start(const std::vector<std::int16_t>& wave, const RegionPair& r,
                  int channel, int key, int velocity) {
    exclusive_class_ = r.exclusive_class();
    channel_ = channel;
    key_ = key;
    velocity_ = velocity;

    if (velocity > 0) {
        // As Polyphone does, the initial attenuation is cut to 40 %: the
        // loudness varies better.
        const float sample_attenuation =
            0.4f * r.tenth_in(Gen::InitialAttenuation, -max_attenuation,
                             max_attenuation);
        const float filter_attenuation =
            0.5f * r.tenth_in(Gen::InitialFilterQ, 0, max_filter_q);
        const float decibels =
            2 * linear_to_db(static_cast<float>(velocity) / 127.0f) -
            sample_attenuation - filter_attenuation;
        note_gain_ = db_to_linear(decibels);
    } else {
        note_gain_ = 0.0f;
    }

    cutoff_ = r.hertz(Gen::InitialFilterCutoffFrequency);
    resonance_ = db_to_linear(r.tenth_in(Gen::InitialFilterQ, 0, max_filter_q));

    vib_lfo_to_pitch_ =
        0.01f * static_cast<float>(r.sum(Gen::VibratoLfoToPitch));
    mod_lfo_to_pitch_ =
        0.01f * static_cast<float>(r.sum(Gen::ModulationLfoToPitch));
    mod_env_to_pitch_ =
        0.01f * static_cast<float>(r.sum(Gen::ModulationEnvelopeToPitch));

    mod_lfo_to_cutoff_ = r.sum(Gen::ModulationLfoToFilterCutoffFrequency);
    mod_env_to_cutoff_ = r.sum(Gen::ModulationEnvelopeToFilterCutoffFrequency);
    dynamic_cutoff_ = mod_lfo_to_cutoff_ != 0 || mod_env_to_cutoff_ != 0;

    mod_lfo_to_volume_ = r.tenth_in(Gen::ModulationLfoToVolume,
                                    -max_lfo_volume, max_lfo_volume);
    dynamic_volume_ = mod_lfo_to_volume_ > 0.05f;

    instrument_pan_ = clamp_f(r.tenth(Gen::Pan), -50.0f, 50.0f);
    instrument_reverb_ = 0.01f * r.tenth(Gen::ReverbEffectsSend);
    instrument_chorus_ = 0.01f * r.tenth(Gen::ChorusEffectsSend);

    vol_env_.start(r, key);
    mod_env_.start(r, key, velocity);
    vib_lfo_.start(r.seconds(Gen::DelayVibratoLfo),
                   r.hertz(Gen::FrequencyVibratoLfo));
    mod_lfo_.start(r.seconds(Gen::DelayModulationLfo),
                   r.hertz(Gen::FrequencyModulationLfo));
    oscillator_.start(wave, r);
    filter_.clear();
    filter_.set_low_pass(cutoff_, resonance_);

    smoothed_cutoff_ = cutoff_;
    state_ = State::Playing;
    length_ = 0;
}

void Voice::end() {
    if (state_ == State::Playing) {
        state_ = State::ReleaseRequested;
    }
}

bool Voice::process(const Channel& channel) {
    if (note_gain_ < non_audible) {
        return false;
    }

    release_if_due(channel);
    if (!vol_env_.process()) {
        return false;
    }

    mod_env_.process();
    vib_lfo_.process();
    mod_lfo_.process();

    const float vib_pitch =
        (0.01f * channel.modulation() + vib_lfo_to_pitch_) * vib_lfo_.value();
    const float mod_pitch = mod_lfo_to_pitch_ * mod_lfo_.value() +
                            mod_env_to_pitch_ * mod_env_.value();
    const float channel_pitch = channel.tune() + channel.pitch_bend();
    const float pitch =
        static_cast<float>(key_) + vib_pitch + mod_pitch + channel_pitch;
    if (!oscillator_.process(block_.data(), pitch)) {
        return false;
    }

    if (dynamic_cutoff_) {
        const float cents =
            static_cast<float>(mod_lfo_to_cutoff_) * mod_lfo_.value() +
            static_cast<float>(mod_env_to_cutoff_) * mod_env_.value();
        const float new_cutoff = cents_to_factor(cents) * cutoff_;
        // At most x0.5 to x2 per block, against pops.
        const float lower = 0.5f * smoothed_cutoff_;
        const float upper = 2.0f * smoothed_cutoff_;
        smoothed_cutoff_ = clamp_f(new_cutoff, lower, upper);
        filter_.set_low_pass(smoothed_cutoff_, resonance_);
    }
    filter_.process(block_.data());

    previous_left_ = current_left_;
    previous_right_ = current_right_;
    previous_reverb_ = current_reverb_;
    previous_chorus_ = current_chorus_;

    // The GM spec squares volume times expression.
    const float ve = channel.volume() * channel.expression();
    const float channel_gain = ve * ve;
    float mix_gain = note_gain_ * channel_gain * vol_env_.value();
    if (dynamic_volume_) {
        mix_gain *= db_to_linear(mod_lfo_to_volume_ * mod_lfo_.value());
    }

    const float angle =
        (pi_f / 200.0f) * (channel.pan() + instrument_pan_ + 50.0f);
    if (angle <= 0.0f) {
        current_left_ = mix_gain;
        current_right_ = 0.0f;
    } else if (angle >= half_pi) {
        current_left_ = 0.0f;
        current_right_ = mix_gain;
    } else {
        current_left_ = mix_gain * std::cos(angle);
        current_right_ = mix_gain * std::sin(angle);
    }

    current_reverb_ =
        clamp_f(channel.reverb_send() + instrument_reverb_, 0.0f, 1.0f);
    current_chorus_ =
        clamp_f(channel.chorus_send() + instrument_chorus_, 0.0f, 1.0f);

    if (length_ == 0) {
        previous_left_ = current_left_;
        previous_right_ = current_right_;
        previous_reverb_ = current_reverb_;
        previous_chorus_ = current_chorus_;
    }

    length_ += clock_.block_size;
    return true;
}

void Voice::release_if_due(const Channel& channel) {
    if (length_ < min_duration_) {
        return;
    }
    if (state_ != State::ReleaseRequested || channel.hold_pedal()) {
        return;
    }

    vol_env_.release();
    mod_env_.release();
    oscillator_.release();
    state_ = State::Released;
}

float Voice::priority() const {
    if (note_gain_ < non_audible) {
        return 0.0f;
    }
    return vol_env_.priority();
}

}  // namespace skynet::audio::meltysynth
