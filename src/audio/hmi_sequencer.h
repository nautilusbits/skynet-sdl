#pragma once

// Port of SkyNet.Game/Audio/HmiSequencer.cs: the song clock both music synths
// share (MidiSynth, SoundFontSynth): events tick at the song's timer rate
// (HMI's 120 Hz, never PPQN x tempo); each step hands the due ones to a sink.
// At the end every note is let go and the song starts again (or stops).

#include <vector>

#include "formats/hmi_file.h"

namespace skynet::audio {

/// What a music synth does with the events HmiSequencer hands it.
class MidiSink {
public:
    virtual ~MidiSink() = default;
    /// One due event (note, controller, program, bend).
    virtual void dispatch(const formats::HmiEvent& event) = 0;
    /// The song reached its end: every held note is let go.
    virtual void all_notes_off() = 0;
};

class HmiSequencer {
public:
    /// Whether the song starts again at its end; off, it stops there.
    bool loop = true;

    /// A song is being sequenced.
    bool playing() const { return playing_; }
    /// The song position in ticks.
    double tick() const { return tick_; }

    /// Starts an event list (sorted by tick) of `length` ticks; false when
    /// there is nothing to play.
    bool play(const std::vector<formats::HmiEvent>& events, int length,
              int ticks_per_second);

    void stop() { playing_ = false; }

    /// Moves the song on by `delta` seconds and dispatches what is due.
    void advance(double delta, MidiSink& sink);

private:
    static constexpr int default_rate = 120;

    std::vector<formats::HmiEvent> events_;
    int pos_ = 0;
    double tick_ = 0.0;
    double ticks_per_second_ = default_rate;
    int length_ = 0;
    bool playing_ = false;
};

}  // namespace skynet::audio
