#pragma once

// Port of SkyNet.Game/Audio/MidiSynth.cs: the HMI sequencer and wavetable synth
// of the Godot port (midi_synth.gd), rendering samples itself instead of driving
// players: 40 voices, each one instrument sample played at note Hz / sample Hz
// (linear interpolation), mono to both channels at velocity dB + channel dB +
// gain_db. Events tick at the song's timer rate (HMI's 120 Hz, never PPQN x
// tempo); controllers 7, 11, 120/123 and 121, programs and pitch bend (+-2
// semitones) are honoured, tempo metas ignored. A note-off lets the voice fade
// at max(90, 48 / release) dB per second until it is 48 dB down. Songs loop.
//
// Single-threaded and deterministic: the same events give the same samples.

#include <array>
#include <cmath>
#include <cstddef>
#include <memory>
#include <vector>

#include "formats/hmi_file.h"
#include "audio/hmi_sequencer.h"
#include "audio/instruments.h"
#include "audio/music_synth.h"

namespace skynet::audio {

class MidiSynth final : public MusicSynthesizer, private MidiSink {
public:
    static constexpr int voices = 40;
    /// Frames between control steps (release fades, event dispatch): 1.5 ms at
    /// 44.1 kHz.
    static constexpr int control_frames = 64;

    explicit MidiSynth(int sample_rate = 44100);

    /// Output frames per second.
    int sample_rate() const { return sample_rate_; }
    /// The synth's overall level (the port's gain_db).
    double gain_db() const { return gain_db_; }
    void set_gain_db(double value) { gain_db_ = value; }
    /// Whether the song starts again at its end; off, it stops there.
    bool loop() const override { return sequencer_.loop; }
    void set_loop(bool value) override { sequencer_.loop = value; }
    /// A song is being sequenced (voices may still ring after it stops).
    bool playing() const { return sequencer_.playing(); }
    /// The song position in ticks.
    double tick() const { return sequencer_.tick(); }
    /// Voices sounding now.
    int active_voices() const;

    /// Starts a song from its beginning, with every instrument it uses built
    /// first.
    void play(const formats::HmiFile& song) override {
        play(song.events(), song.length(), song.rate());
    }

    /// Starts an event list (sorted by tick) of `length` ticks at
    /// `ticks_per_second`.
    void play(const std::vector<formats::HmiEvent>& events, int length,
              int ticks_per_second);

    /// Silences everything at once.
    void stop();

    /// Renders interleaved stereo frames into `stereo` (overwritten);
    /// `float_count` is the number of floats, so frames = count / 2.
    void render(float* stereo, std::size_t float_count) override;

private:
    struct Voice {
        bool playing = false;
        int channel = -1;
        int note = -1;
        bool on = false;
        int age = 0;
        double release = 0.2;
        double velocity_db = 0.0;
        double channel_db = 0.0;
        double volume_db = 0.0;
        std::shared_ptr<const Instrument> instrument;
        double position = 0.0;
        double step = 0.0;
    };

    struct Channel {
        int program = 0;
        int volume = 100;
        int expression = 127;
        double bend = 1.0;
    };

    /// One control step: fade released voices, then move the song on and
    /// dispatch (the order of the port's _process).
    void control(double delta);
    void mix(float* stereo, int frames);
    void reset_channels();
    void dispatch(const formats::HmiEvent& event) override;

    static double linear_to_db(double linear) { return 20 * std::log10(linear); }
    double channel_db(int channel) const;
    void update_channel_volume(int channel);
    static double note_hz(int note) { return 440 * std::pow(2, (note - 69) / 12.0); }
    void apply_pitch(Voice& voice);
    std::shared_ptr<const Instrument> program_instrument(int program);
    std::shared_ptr<const Instrument> drum_instrument(int note);
    void note_on(int channel, int note, int velocity);
    void note_off(int channel, int note);
    void channel_notes_off(int channel);
    void all_notes_off() override;
    void release_voices(double delta);
    /// Builds every instrument the events can ask for (the port's
    /// _song_items): each melodic note's program, the drum notes, and every
    /// program set on a channel that plays notes (a looping song carries a
    /// channel's last program into its next pass).
    void warm_up(const std::vector<formats::HmiEvent>& events);

    std::array<Voice, voices> voices_;
    std::array<Channel, 16> channels_;
    std::array<std::shared_ptr<const Instrument>, 128> programs_;
    std::array<std::shared_ptr<const Instrument>, 128> drums_;
    HmiSequencer sequencer_;
    int age_ = 0;
    int control_left_ = 0;
    int sample_rate_;
    double gain_db_ = -4;
};

}  // namespace skynet::audio
