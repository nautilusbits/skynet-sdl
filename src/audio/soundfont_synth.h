#pragma once

// Port of SkyNet.Game/Audio/SoundFontSynth.cs: MUSIC = SOUNDFONT (issue #70),
// the songs' events through a user .sf2, on the same clock as MidiSynth
// (HmiSequencer, a step every MidiSynth::control_frames frames), played by a
// C++ port of MeltySynth 2.4.1 (src/audio/meltysynth, MIT), the C#
// port's synth, so the samples match it. The songs are General MIDI (SC-55
// era): channel 10 (index 9) is drums, the .sf2's percussion bank 128; its
// programs pick GS kits (25: TR-808, 48: orchestra). What goes through: notes,
// programs, pitch bend, the controllers MidiSynth honours (7, 11, 120, 121,
// 123) and the GM ones it cannot (1 modulation, 10 pan, 64 sustain, 91 reverb,
// 93 chorus), which the songs use. HMI's private controllers (103-119), bank
// select and tempo metas are dropped.
//
//   HmiSequencer --> to_midi --> Synthesizer (MeltySynth, .sf2) --> left /
//   right --> interleaved
//
// Single-threaded and deterministic: the same events give the same samples.

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

#include "formats/hmi_file.h"
#include "audio/hmi_sequencer.h"
#include "audio/music_synth.h"

namespace skynet::audio {

namespace meltysynth {
class SoundFont;
class Synthesizer;
}  // namespace meltysynth

/// One channel message (status high nibble, two data bytes).
struct MidiMessage {
    int channel = 0;
    int command = 0;
    int data1 = 0;
    int data2 = 0;

    bool operator==(const MidiMessage& o) const {
        return channel == o.channel && command == o.command &&
               data1 == o.data1 && data2 == o.data2;
    }
};

/// A parsed .sf2 (SoundFont 2; SF3 is not read), shared by the synths made
/// from it; immutable once read.
class SoundFont {
public:
    /// Reads a .sf2; throws std::runtime_error when it does not read.
    explicit SoundFont(const std::vector<std::uint8_t>& sf2);
    ~SoundFont();
    SoundFont(const SoundFont&) = delete;
    SoundFont& operator=(const SoundFont&) = delete;

private:
    friend class SoundFontSynth;
    std::unique_ptr<const meltysynth::SoundFont> font_;
};

class SoundFontSynth final : public MusicSynthesizer, private MidiSink {
public:
    /// Throws std::invalid_argument for a rate outside 16000-192000 Hz.
    explicit SoundFontSynth(std::shared_ptr<SoundFont> font,
                            int sample_rate = 44100);
    ~SoundFontSynth() override;
    SoundFontSynth(const SoundFontSynth&) = delete;
    SoundFontSynth& operator=(const SoundFontSynth&) = delete;

    /// Output frames per second.
    int sample_rate() const { return sample_rate_; }

    bool loop() const override { return sequencer_.loop; }
    void set_loop(bool value) override { sequencer_.loop = value; }

    /// Reads a .sf2; throws std::runtime_error when it does not read.
    static std::shared_ptr<SoundFont> parse(const std::vector<std::uint8_t>& sf2);

    void play(const formats::HmiFile& song) override {
        play(song.events(), song.length(), song.rate());
    }

    /// Starts an event list (sorted by tick) of `length` ticks at
    /// `ticks_per_second`.
    void play(const std::vector<formats::HmiEvent>& events, int length,
              int ticks_per_second);

    void render(float* stereo, std::size_t float_count) override;

    /// The MIDI message of an HMI event; nullopt for what is dropped. A
    /// bend's 14-bit value splits into its low and high 7 bits (12000 -> 96,
    /// 93).
    static std::optional<MidiMessage> to_midi(const formats::HmiEvent& e);

private:
    void dispatch(const formats::HmiEvent& event) override;
    /// The song's end: notes released (they ring out), as MidiSynth does.
    void all_notes_off() override;

    std::shared_ptr<SoundFont> font_;
    std::unique_ptr<meltysynth::Synthesizer> synth_;
    HmiSequencer sequencer_;
    std::vector<float> left_;
    std::vector<float> right_;
    int sample_rate_;
    int control_left_ = 0;
};

}  // namespace skynet::audio
