// Port of MeltySynth 2.4.1 (C#, MIT, Copyright (C) 2021 Nobuaki Tanaka;
// THIRD-PARTY-NOTICES.txt): Synthesizer and VoiceCollection.

#include "audio/meltysynth/synthesizer.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <stdexcept>
#include <utility>

#include "audio/meltysynth/sf_math.h"

namespace skynet::audio::meltysynth {

namespace {

constexpr int note_off_cmd = 0x80;
constexpr int note_on_cmd = 0x90;
constexpr int controller_cmd = 0xB0;
constexpr int program_cmd = 0xC0;
constexpr int pitch_bend_cmd = 0xE0;

constexpr int cc_bank = 0x00;
constexpr int cc_modulation = 0x01;
constexpr int cc_modulation_fine = 0x21;
constexpr int cc_data_entry = 0x06;
constexpr int cc_data_entry_fine = 0x26;
constexpr int cc_volume = 0x07;
constexpr int cc_volume_fine = 0x27;
constexpr int cc_pan = 0x0A;
constexpr int cc_pan_fine = 0x2A;
constexpr int cc_expression = 0x0B;
constexpr int cc_expression_fine = 0x2B;
constexpr int cc_hold = 0x40;
constexpr int cc_reverb = 0x5B;
constexpr int cc_chorus = 0x5D;
constexpr int cc_rpn = 0x65;
constexpr int cc_rpn_fine = 0x64;
constexpr int cc_sound_off = 0x78;
constexpr int cc_reset = 0x79;
constexpr int cc_notes_off = 0x7B;

/// Banks from 128 are drum kits.
constexpr int drum_bank = 128;
/// The voice must sound at least 2 ms before it releases.
constexpr int min_duration_per_second = 500;
constexpr double chorus_delay = 0.002;
constexpr double chorus_depth = 0.0019;
constexpr double chorus_frequency = 0.4;
/// Gains closer than this are written flat, not ramped.
constexpr double ramp_threshold = 1.0e-3;

/// Bank in the high 16 bits, patch in the low (C# int, wrapping).
int preset_id(int bank, int patch) {
    return static_cast<int>((static_cast<std::uint32_t>(bank) << 16) |
                            static_cast<std::uint32_t>(patch));
}

int checked_rate(int sample_rate) {
    if (sample_rate < Synthesizer::min_rate ||
        sample_rate > Synthesizer::max_rate) {
        throw std::invalid_argument(
            "the sample rate must be between 16000 and 192000");
    }
    return sample_rate;
}

}  // namespace

Synthesizer::Voices::Voices(VoiceClock clock, int min_duration) {
    for (int i = 0; i < max_polyphony; ++i) {
        owned_.push_back(std::make_unique<Voice>(clock, min_duration));
        all_.push_back(owned_.back().get());
    }
}

Voice* Synthesizer::Voices::request(const InstrumentRegion& region,
                                    int channel) {
    // A voice of the same exclusive class on the channel is reused, so the
    // class sounds once at a time.
    const int exclusive = region.exclusive_class();
    if (exclusive != 0) {
        for (std::size_t i = 0; i < active_; ++i) {
            Voice* v = all_[i];
            if (v->exclusive_class() == exclusive && v->channel() == channel) {
                return v;
            }
        }
    }

    if (active_ < all_.size()) {
        return all_[active_++];
    }

    // Every voice busy: the lowest priority goes, the oldest on a tie.
    Voice* candidate = nullptr;
    float lowest = std::numeric_limits<float>::max();
    for (std::size_t i = 0; i < active_; ++i) {
        Voice* v = all_[i];
        const float priority = v->priority();
        if (priority < lowest) {
            lowest = priority;
            candidate = v;
        } else if (priority == lowest && candidate != nullptr &&
                   v->length() > candidate->length()) {
            candidate = v;
        }
    }
    return candidate;
}

void Synthesizer::Voices::process(const std::vector<Channel>& channels) {
    std::size_t i = 0;
    while (i < active_) {
        Voice* v = all_[i];
        if (v->process(channels[static_cast<std::size_t>(v->channel())])) {
            ++i;
            continue;
        }
        --active_;
        std::swap(all_[i], all_[active_]);
    }
}

Synthesizer::Synthesizer(const SoundFont& font, int sample_rate)
    : font_(font),
      sample_rate_(checked_rate(sample_rate)),
      voices_(VoiceClock{sample_rate, block_size},
              sample_rate / min_duration_per_second),
      block_left_(block_size),
      block_right_(block_size),
      reverb_(sample_rate),
      reverb_input_(block_size),
      reverb_left_(block_size),
      reverb_right_(block_size),
      chorus_(sample_rate, chorus_delay, chorus_depth, chorus_frequency),
      chorus_in_left_(block_size),
      chorus_in_right_(block_size),
      chorus_left_(block_size),
      chorus_right_(block_size) {
    // The lowest id is the default: the piano in a GM bank. The first of a
    // repeated id wins.
    int min_id = std::numeric_limits<int>::max();
    for (const Preset& p : font_.presets()) {
        const int id = preset_id(p.bank_number(), p.patch_number());
        presets_.emplace(id, &p);
        if (id < min_id) {
            default_preset_ = &p;
            min_id = id;
        }
    }

    channels_.reserve(channel_count);
    for (int i = 0; i < channel_count; ++i) {
        channels_.emplace_back(i == percussion_channel ? ChannelKind::Percussion
                                                       : ChannelKind::Melodic);
    }
}

void Synthesizer::process_midi_message(int channel, int command, int data1,
                                       int data2) {
    if (channel < 0 || channel >= channel_count) {
        return;
    }

    Channel& ch = channels_[static_cast<std::size_t>(channel)];
    switch (command) {
        case note_off_cmd:
            note_off(channel, data1);
            return;
        case note_on_cmd:
            note_on(channel, data1, data2);
            return;
        case program_cmd:
            ch.set_patch(data1);
            return;
        case pitch_bend_cmd:
            ch.set_pitch_bend(data1, data2);
            return;
        case controller_cmd:
            break;
        default:
            return;
    }

    switch (data1) {
        case cc_bank: ch.set_bank(data2); return;
        case cc_modulation: ch.set_modulation_coarse(data2); return;
        case cc_modulation_fine: ch.set_modulation_fine(data2); return;
        case cc_data_entry: ch.data_entry_coarse(data2); return;
        case cc_data_entry_fine: ch.data_entry_fine(data2); return;
        case cc_volume: ch.set_volume_coarse(data2); return;
        case cc_volume_fine: ch.set_volume_fine(data2); return;
        case cc_pan: ch.set_pan_coarse(data2); return;
        case cc_pan_fine: ch.set_pan_fine(data2); return;
        case cc_expression: ch.set_expression_coarse(data2); return;
        case cc_expression_fine: ch.set_expression_fine(data2); return;
        case cc_hold: ch.set_hold_pedal(data2); return;
        case cc_reverb: ch.set_reverb_send(data2); return;
        case cc_chorus: ch.set_chorus_send(data2); return;
        case cc_rpn: ch.set_rpn_coarse(data2); return;
        case cc_rpn_fine: ch.set_rpn_fine(data2); return;
        case cc_sound_off: note_off_all(channel, NoteStop::Immediate); return;
        case cc_reset: reset_all_controllers(channel); return;
        case cc_notes_off: note_off_all(channel, NoteStop::Release); return;
        default: return;
    }
}

void Synthesizer::note_off(int channel, int key) {
    if (channel < 0 || channel >= channel_count) {
        return;
    }
    for (Voice* v : voices_) {
        if (v->channel() == channel && v->key() == key) {
            v->end();
        }
    }
}

const Preset& Synthesizer::preset_for(const Channel& channel) const {
    const auto found =
        presets_.find(preset_id(channel.bank_number(), channel.patch_number()));
    if (found != presets_.end()) {
        return *found->second;
    }

    // The GM set: the patch in bank 0, or for drums the standard kit 128:0.
    const int gm = channel.bank_number() < drum_bank
                       ? channel.patch_number()
                       : preset_id(drum_bank, 0);
    const auto fallback = presets_.find(gm);
    if (fallback != presets_.end()) {
        return *fallback->second;
    }
    return *default_preset_;
}

void Synthesizer::note_on(int channel, int key, int velocity) {
    if (velocity == 0) {
        note_off(channel, key);
        return;
    }
    if (channel < 0 || channel >= channel_count) {
        return;
    }

    // A font may stack more regions on a key than there are voices: past
    // that each start would only steal one just started.
    int started = 0;
    const Preset& preset =
        preset_for(channels_[static_cast<std::size_t>(channel)]);
    for (const PresetRegion& pr : preset.regions()) {
        if (!pr.contains(key, velocity)) {
            continue;
        }
        for (const InstrumentRegion& ir : pr.instrument().regions()) {
            if (!ir.contains(key, velocity)) {
                continue;
            }
            Voice* v = voices_.request(ir, channel);
            if (v == nullptr) {
                continue;
            }
            v->start(font_.wave_data(), RegionPair(pr, ir), channel, key,
                     velocity);
            if (++started == max_polyphony) {
                return;
            }
        }
    }
}

void Synthesizer::note_off_all(NoteStop how) {
    if (how == NoteStop::Immediate) {
        voices_.clear();
        return;
    }
    for (Voice* v : voices_) {
        v->end();
    }
}

void Synthesizer::note_off_all(int channel, NoteStop how) {
    for (Voice* v : voices_) {
        if (v->channel() != channel) {
            continue;
        }
        if (how == NoteStop::Immediate) {
            v->kill();
        } else {
            v->end();
        }
    }
}

void Synthesizer::reset_all_controllers(int channel) {
    if (channel < 0 || channel >= channel_count) {
        return;
    }
    channels_[static_cast<std::size_t>(channel)].reset_controllers();
}

void Synthesizer::reset() {
    voices_.clear();
    for (Channel& ch : channels_) {
        ch.reset();
    }
    reverb_.mute();
    chorus_.mute();
    block_read_ = block_size;
}

void Synthesizer::render(float* left, float* right, std::size_t frames) {
    std::size_t wrote = 0;
    while (wrote < frames) {
        if (block_read_ == block_size) {
            render_block();
            block_read_ = 0;
        }

        const std::size_t run =
            std::min<std::size_t>(block_size - block_read_, frames - wrote);
        std::copy_n(block_left_.data() + block_read_, run, left + wrote);
        std::copy_n(block_right_.data() + block_read_, run, right + wrote);
        block_read_ += run;
        wrote += run;
    }
}

void Synthesizer::render_block() {
    voices_.process(channels_);

    std::fill(block_left_.begin(), block_left_.end(), 0.0f);
    std::fill(block_right_.begin(), block_right_.end(), 0.0f);
    for (const Voice* v : voices_) {
        write_block(master_volume_ * v->previous_left(),
                    master_volume_ * v->current_left(), v->block(),
                    block_left_.data());
        write_block(master_volume_ * v->previous_right(),
                    master_volume_ * v->current_right(), v->block(),
                    block_right_.data());
    }

    std::fill(chorus_in_left_.begin(), chorus_in_left_.end(), 0.0f);
    std::fill(chorus_in_right_.begin(), chorus_in_right_.end(), 0.0f);
    for (const Voice* v : voices_) {
        write_block(v->previous_chorus() * v->previous_left(),
                    v->current_chorus() * v->current_left(), v->block(),
                    chorus_in_left_.data());
        write_block(v->previous_chorus() * v->previous_right(),
                    v->current_chorus() * v->current_right(), v->block(),
                    chorus_in_right_.data());
    }
    chorus_.process(chorus_in_left_.data(), chorus_in_right_.data(),
                    chorus_left_.data(), chorus_right_.data(), block_size);
    multiply_add(master_volume_, chorus_left_.data(), block_left_.data(),
                 block_size);
    multiply_add(master_volume_, chorus_right_.data(), block_right_.data(),
                 block_size);

    std::fill(reverb_input_.begin(), reverb_input_.end(), 0.0f);
    const float gain = reverb_.input_gain();
    for (const Voice* v : voices_) {
        write_block(gain * v->previous_reverb() *
                        (v->previous_left() + v->previous_right()),
                    gain * v->current_reverb() *
                        (v->current_left() + v->current_right()),
                    v->block(), reverb_input_.data());
    }
    reverb_.process(reverb_input_.data(), reverb_left_.data(),
                    reverb_right_.data(), block_size);
    multiply_add(master_volume_, reverb_left_.data(), block_left_.data(),
                 block_size);
    multiply_add(master_volume_, reverb_right_.data(), block_right_.data(),
                 block_size);
}

void Synthesizer::write_block(float previous, float current,
                              const float* source, float* destination) const {
    if (max_f(previous, current) < non_audible) {
        return;
    }

    if (std::fabs(current - previous) < ramp_threshold) {
        multiply_add(current, source, destination, block_size);
        return;
    }
    const float step = inverse_block_ * (current - previous);
    multiply_add(previous, step, source, destination, block_size);
}

}  // namespace skynet::audio::meltysynth
