// Port of SkyNet.Game/Audio/SoundFontSynth.cs, on the MeltySynth port.

#include "audio/soundfont_synth.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <utility>

#include "audio/meltysynth/sound_font.h"
#include "audio/meltysynth/synthesizer.h"
#include "audio/midi_synth.h"

namespace skynet::audio {

namespace {

constexpr int note_on = 0x90;
constexpr int note_off = 0x80;
constexpr int controller = 0xB0;
constexpr int program = 0xC0;
constexpr int pitch_bend = 0xE0;
constexpr int seven_bits = 0x7F;
constexpr int cc_modulation = 1;
constexpr int cc_volume = 7;
constexpr int cc_pan = 10;
constexpr int cc_sustain = 64;
constexpr int cc_reverb = 91;
constexpr int cc_chorus = 93;
constexpr int cc_expression = 11;
constexpr int cc_sound_off = 120;
constexpr int cc_reset_controllers = 121;
constexpr int cc_notes_off = 123;
/// MeltySynth's level (its default 0.5, +8 dB) so a song sounds about as
/// loud as MidiSynth's: GeneralUser GS over T200.HMI, RMS -21 dBFS both.
constexpr float master_volume = 1.25f;

/// A broken font's samples held to +-8 and its NaN or infinity as
/// silence, not as a mixer-wide NaN; a real font's (peaks under 2) pass.
constexpr float max_sample = 8.0f;

float finite(float v) {
    if (!std::isfinite(v)) {
        return 0.0f;
    }
    return std::clamp(v, -max_sample, max_sample);
}

bool honoured(int cc) {
    switch (cc) {
        case cc_modulation:
        case cc_volume:
        case cc_expression:
        case cc_pan:
        case cc_sustain:
        case cc_reverb:
        case cc_chorus:
        case cc_sound_off:
        case cc_reset_controllers:
        case cc_notes_off:
            return true;
        default:
            return false;
    }
}

}  // namespace

SoundFont::SoundFont(const std::vector<std::uint8_t>& sf2)
    : font_(std::make_unique<meltysynth::SoundFont>(sf2.data(), sf2.size())) {}

SoundFont::~SoundFont() = default;

std::shared_ptr<SoundFont> SoundFontSynth::parse(
    const std::vector<std::uint8_t>& sf2) {
    return std::make_shared<SoundFont>(sf2);
}

SoundFontSynth::SoundFontSynth(std::shared_ptr<SoundFont> font, int sample_rate)
    : font_(std::move(font)),
      left_(MidiSynth::control_frames),
      right_(MidiSynth::control_frames),
      sample_rate_(sample_rate) {
    if (!font_) {
        throw std::invalid_argument("no SoundFont");
    }

    synth_ = std::make_unique<meltysynth::Synthesizer>(*font_->font_,
                                                       sample_rate_);
    synth_->set_master_volume(master_volume);
}

SoundFontSynth::~SoundFontSynth() = default;

void SoundFontSynth::play(const std::vector<formats::HmiEvent>& events,
                          int length, int ticks_per_second) {
    synth_->reset();
    control_left_ = 0;
    sequencer_.play(events, length, ticks_per_second);
}

void SoundFontSynth::render(float* stereo, std::size_t float_count) {
    const int frames = static_cast<int>(float_count / 2);
    int done = 0;
    while (done < frames) {
        if (control_left_ == 0) {
            sequencer_.advance(
                static_cast<double>(MidiSynth::control_frames) / sample_rate_,
                *this);
            control_left_ = MidiSynth::control_frames;
        }

        const int run = std::min(control_left_, frames - done);
        synth_->render(left_.data(), right_.data(),
                       static_cast<std::size_t>(run));
        for (int f = 0; f < run; ++f) {
            const auto at = static_cast<std::size_t>(done + f) * 2;
            stereo[at] = finite(left_[static_cast<std::size_t>(f)]);
            stereo[at + 1] = finite(right_[static_cast<std::size_t>(f)]);
        }
        done += run;
        control_left_ -= run;
    }
}

std::optional<MidiMessage> SoundFontSynth::to_midi(const formats::HmiEvent& e) {
    const int ch = e.channel & 0x0F;
    switch (e.kind) {
        case note_on:
        case note_off:
            return MidiMessage{ch, e.kind, e.data1, e.data2};
        case program:
            return MidiMessage{ch, program, e.data1, 0};
        case pitch_bend:
            return MidiMessage{ch, pitch_bend, e.data1 & seven_bits,
                               (e.data1 >> 7) & seven_bits};
        case controller:
            if (!honoured(e.data1)) {
                return std::nullopt;
            }
            return MidiMessage{ch, controller, e.data1, e.data2};
        default:
            return std::nullopt;
    }
}

void SoundFontSynth::dispatch(const formats::HmiEvent& event) {
    const std::optional<MidiMessage> m = to_midi(event);
    if (!m) {
        return;
    }

    synth_->process_midi_message(m->channel, m->command, m->data1, m->data2);
}

void SoundFontSynth::all_notes_off() {
    synth_->note_off_all(meltysynth::NoteStop::Release);
}

}  // namespace skynet::audio
