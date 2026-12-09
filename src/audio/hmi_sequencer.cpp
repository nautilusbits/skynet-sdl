// Port of SkyNet.Game/Audio/HmiSequencer.cs.

#include "audio/hmi_sequencer.h"

namespace skynet::audio {

bool HmiSequencer::play(const std::vector<formats::HmiEvent>& events,
                        int length, int ticks_per_second) {
    events_ = events;
    length_ = length;
    ticks_per_second_ = ticks_per_second > 0 ? ticks_per_second : default_rate;
    pos_ = 0;
    tick_ = 0;
    playing_ = !events_.empty() && length_ > 0;
    return playing_;
}

void HmiSequencer::advance(double delta, MidiSink& sink) {
    if (!playing_) {
        return;
    }

    tick_ += delta * ticks_per_second_;
    while (pos_ < static_cast<int>(events_.size()) &&
           events_[static_cast<std::size_t>(pos_)].tick <= tick_) {
        sink.dispatch(events_[static_cast<std::size_t>(pos_)]);
        pos_++;
    }

    if (pos_ < static_cast<int>(events_.size())) {
        return;
    }

    sink.all_notes_off();
    if (!loop) {
        playing_ = false;
        return;
    }

    pos_ = 0;
    tick_ -= length_;
    if (tick_ < 0 || tick_ > ticks_per_second_) {
        tick_ = 0;
    }
}

}  // namespace skynet::audio
