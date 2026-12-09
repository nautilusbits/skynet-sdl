#include "audio/midi_synth.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace skynet::audio {

namespace {

constexpr double release_db_per_second = 90;
constexpr double min_db = -48;

}  // namespace

MidiSynth::MidiSynth(int sample_rate) : sample_rate_(sample_rate) {
    if (sample_rate <= 0) {
        throw std::invalid_argument("sample rate must be above 0");
    }

    reset_channels();
}

int MidiSynth::active_voices() const {
    int count = 0;
    for (const Voice& voice : voices_) {
        if (voice.playing) {
            count++;
        }
    }

    return count;
}

void MidiSynth::play(const std::vector<formats::HmiEvent>& events,
                     int length, int ticks_per_second) {
    stop();
    control_left_ = 0;
    reset_channels();
    if (sequencer_.play(events, length, ticks_per_second)) {
        warm_up(events);
    }
}

void MidiSynth::stop() {
    sequencer_.stop();
    for (Voice& voice : voices_) {
        voice.playing = false;
        voice.on = false;
        voice.channel = -1;
        voice.instrument.reset();
    }
}

void MidiSynth::render(float* stereo, std::size_t float_count) {
    const int frames = static_cast<int>(float_count / 2);
    int done = 0;
    while (done < frames) {
        if (control_left_ == 0) {
            control(static_cast<double>(control_frames) / sample_rate_);
            control_left_ = control_frames;
        }

        const int run = std::min(control_left_, frames - done);
        mix(stereo + static_cast<std::size_t>(done) * 2, run);
        done += run;
        control_left_ -= run;
    }
}

void MidiSynth::control(double delta) {
    release_voices(delta);
    sequencer_.advance(delta, *this);
}

void MidiSynth::mix(float* stereo, int frames) {
    std::fill(stereo, stereo + static_cast<std::size_t>(frames) * 2, 0.0f);
    for (Voice& voice : voices_) {
        if (!voice.playing || !voice.instrument) {
            continue;
        }

        const Instrument& instrument = *voice.instrument;
        const std::vector<float>& samples = instrument.samples;
        const auto size = static_cast<double>(samples.size());
        const auto last = static_cast<int>(samples.size()) - 1;
        const float gain = static_cast<float>(std::pow(10, voice.volume_db / 20));
        for (int f = 0; f < frames; f++) {
            if (voice.position >= size) {
                if (instrument.loop_begin < 0) {
                    voice.playing = false;
                    voice.channel = -1;
                    break;
                }

                voice.position -= size - instrument.loop_begin;
            }

            const int i = static_cast<int>(voice.position);
            const auto t = static_cast<float>(voice.position - i);
            const int next = i < last ? i + 1
                            : instrument.loop_begin >= 0 ? instrument.loop_begin
                                                         : i;
            const float s =
                (samples[static_cast<std::size_t>(i)] +
                 (samples[static_cast<std::size_t>(next)] -
                  samples[static_cast<std::size_t>(i)]) *
                     t) *
                gain;
            stereo[static_cast<std::size_t>(f) * 2] += s;
            stereo[static_cast<std::size_t>(f) * 2 + 1] += s;
            voice.position += voice.step;
        }
    }
}

void MidiSynth::reset_channels() {
    for (Channel& channel : channels_) {
        channel = Channel{};
    }
}

void MidiSynth::dispatch(const formats::HmiEvent& event) {
    const int channel = event.channel & 0x0F;
    switch (event.kind) {
        case 0x90:
            note_on(channel, event.data1, event.data2);
            break;
        case 0x80:
            note_off(channel, event.data1);
            break;
        case 0xB0:
            switch (event.data1) {
                case 7:
                    channels_[static_cast<std::size_t>(channel)].volume =
                        event.data2;
                    update_channel_volume(channel);
                    break;
                case 11:
                    channels_[static_cast<std::size_t>(channel)].expression =
                        event.data2;
                    update_channel_volume(channel);
                    break;
                case 120:
                case 123:
                    channel_notes_off(channel);
                    break;
                case 121: {
                    Channel& settings = channels_[static_cast<std::size_t>(channel)];
                    settings.volume = 100;
                    settings.expression = 127;
                    settings.bend = 1;
                    break;
                }
                default:
                    break;
            }

            break;
        case 0xC0:
            channels_[static_cast<std::size_t>(channel)].program = event.data1;
            break;
        case 0xE0:
            channels_[static_cast<std::size_t>(channel)].bend =
                std::pow(2, (event.data1 - 8192) / 8192.0 * 2 / 12);
            for (Voice& voice : voices_) {
                if (voice.channel == channel && voice.on) {
                    apply_pitch(voice);
                }
            }

            break;
        default:
            break;
    }
}

double MidiSynth::channel_db(int channel) const {
    const Channel& settings = channels_[static_cast<std::size_t>(channel)];
    return linear_to_db(std::max(
        settings.volume / 127.0 * (settings.expression / 127.0), 0.0005));
}

void MidiSynth::update_channel_volume(int channel) {
    for (Voice& voice : voices_) {
        if (voice.channel == channel && voice.on) {
            voice.channel_db = channel_db(channel);
            voice.volume_db = voice.velocity_db + voice.channel_db + gain_db_;
        }
    }
}

void MidiSynth::apply_pitch(Voice& voice) {
    if (!voice.instrument) {
        return;
    }

    const Instrument& instrument = *voice.instrument;
    const double pitch =
        instrument.fixed
            ? 1.0
            : std::clamp(note_hz(voice.note) *
                             channels_[static_cast<std::size_t>(voice.channel)]
                                 .bend /
                             instrument.hz,
                         0.05, 20.0);
    voice.step = pitch * Instruments::rate / sample_rate_;
}

std::shared_ptr<const Instrument> MidiSynth::program_instrument(int program) {
    program = std::clamp(program, 0, 127);
    std::shared_ptr<const Instrument>& slot =
        programs_[static_cast<std::size_t>(program)];
    if (!slot) {
        slot = std::make_shared<const Instrument>(
            Instruments::build_program(program));
    }

    return slot;
}

std::shared_ptr<const Instrument> MidiSynth::drum_instrument(int note) {
    note = std::clamp(note, 0, 127);
    std::shared_ptr<const Instrument>& slot =
        drums_[static_cast<std::size_t>(note)];
    if (!slot) {
        slot = std::make_shared<const Instrument>(Instruments::build_drum(note));
    }

    return slot;
}

void MidiSynth::note_on(int channel, int note, int velocity) {
    const std::shared_ptr<const Instrument> instrument =
        channel == 9 ? drum_instrument(note)
                     : program_instrument(
                           channels_[static_cast<std::size_t>(channel)].program);
    // Retrigger the same note, else a free voice, else the oldest.
    int slot = -1;
    for (int i = 0; i < voices; i++) {
        const Voice& voice = voices_[static_cast<std::size_t>(i)];
        if (voice.channel == channel && voice.note == note && voice.on) {
            slot = i;
            break;
        }
    }

    if (slot < 0) {
        for (int i = 0; i < voices; i++) {
            if (!voices_[static_cast<std::size_t>(i)].playing) {
                slot = i;
                break;
            }
        }
    }

    if (slot < 0) {
        int oldest = -1;
        for (int i = 0; i < voices; i++) {
            const int age = voices_[static_cast<std::size_t>(i)].age;
            if (oldest < 0 || age < oldest) {
                oldest = age;
                slot = i;
            }
        }
    }

    age_++;
    Voice& pick = voices_[static_cast<std::size_t>(slot)];
    pick.channel = channel;
    pick.note = note;
    pick.on = true;
    pick.age = age_;
    pick.release = instrument->release;
    pick.velocity_db = linear_to_db(std::max(velocity / 127.0, 0.01)) +
                       instrument->gain_db;
    pick.channel_db = channel_db(channel);
    pick.instrument = instrument;
    apply_pitch(pick);
    pick.volume_db = pick.velocity_db + pick.channel_db + gain_db_;
    pick.playing = true;
    pick.position = 0;
}

void MidiSynth::note_off(int channel, int note) {
    for (Voice& voice : voices_) {
        if (voice.channel == channel && voice.note == note && voice.on) {
            voice.on = false;
        }
    }
}

void MidiSynth::channel_notes_off(int channel) {
    for (Voice& voice : voices_) {
        if (voice.channel == channel && voice.on) {
            voice.on = false;
        }
    }
}

void MidiSynth::all_notes_off() {
    for (Voice& voice : voices_) {
        voice.on = false;
    }
}

void MidiSynth::release_voices(double delta) {
    for (Voice& voice : voices_) {
        if (voice.on || !voice.playing) {
            continue;
        }

        const double release = std::max(voice.release, 0.02);
        voice.volume_db -=
            delta * std::max(release_db_per_second, 48 / release);
        if (voice.volume_db < min_db + gain_db_) {
            voice.playing = false;
            voice.channel = -1;
        }
    }
}

void MidiSynth::warm_up(const std::vector<formats::HmiEvent>& events) {
    std::array<int, 16> program{};
    int noted = 0;
    for (const formats::HmiEvent& event : events) {
        const int channel = event.channel & 0x0F;
        if (event.kind == 0x90) {
            if (channel == 9) {
                drum_instrument(event.data1);
            } else {
                program_instrument(program[static_cast<std::size_t>(channel)]);
                noted |= 1 << channel;
            }
        } else if (event.kind == 0xC0 && channel != 9) {
            program[static_cast<std::size_t>(channel)] = event.data1;
        }
    }

    for (const formats::HmiEvent& event : events) {
        const int channel = event.channel & 0x0F;
        if (event.kind == 0xC0 && channel != 9 &&
            ((noted >> channel) & 1) != 0) {
            program_instrument(event.data1);
        }
    }
}

}  // namespace skynet::audio
