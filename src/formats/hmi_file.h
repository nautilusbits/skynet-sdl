#pragma once

// Port of SkyNet.Formats/HmiFile.cs: an HMI SOS song
// ("HMI-MIDISONG061595"), the loose T*.HMI / TITLE.HMI the DOS game plays.
// Header: 0xD2 u16 ticks per beat (informational), 0xD4 u16 timer rate in Hz
// (every song ticks at it, 120), 0xE4 u16 track count, 0xE8 u32 offset of the
// u32 track-offset table. A track ("HMI-MIDITRACK") has its event stream at
// track + u32 [+0x57] and ends where the next track in file order starts.
// Events are MIDI with running status, except that a note-on carries a varlen
// duration after the velocity (no note-offs; they are materialised here at
// tick + max(duration, 1)) and 0xFE starts an HMI-private event of fixed
// length per sub-type. Ported there from the Godot port's hmi_file.gd;
// synthesis is not part of this.

#include <map>
#include <optional>
#include <string>
#include <vector>

#include "formats/bytes.h"

namespace skynet::formats {

/// One timed event of an HMI song. `kind` is the MIDI status nibble (0x80 note
/// off, 0x90 note on, 0xB0 controller, 0xC0 program, 0xE0 pitch bend with
/// data1 = 0..16383) or 0x51 for a tempo meta (data1 = us per beat).
struct HmiEvent {
    int tick = 0;
    int kind = 0;
    int channel = 0;
    int data1 = 0;
    int data2 = 0;

    bool operator==(const HmiEvent& other) const {
        return tick == other.tick && kind == other.kind &&
               channel == other.channel && data1 == other.data1 &&
               data2 == other.data2;
    }
};

/// How one track's event stream ended (the Godot port's debug stats).
struct HmiTrackInfo {
    int offset = 0;
    int event_start = 0;
    int end_tick = 0;
    std::string end;
};

class HmiFile {
public:
    static constexpr const char* magic = "HMI-MIDISONG061595";
    static constexpr const char* track_magic = "HMI-MIDITRACK";
    static constexpr int max_tracks = 256;

    /// Bytes past the sub-type byte that an 0xFE event skips (FE 10 adds its
    /// byte[4] + 5); 0 for an unknown sub-type.
    static int private_event_length(int sub);

    /// Parse a song; nullopt when the magic, the track count or the table is
    /// wrong.
    static std::optional<HmiFile> parse(ByteSpan bytes);

    /// 0xD2, 96 when the file says 0.
    int division() const { return division_; }
    /// 0xD4 ticks per second, 120 when the file says 0 or more than 1000.
    int rate() const { return rate_; }
    /// The longest track's end tick.
    int length() const { return length_; }
    /// Every track's events, stably sorted by tick; at one tick controllers,
    /// programs, bends and tempo first, then note-offs, then note-ons.
    const std::vector<HmiEvent>& events() const { return events_; }
    /// Per distinct, valid track in table order.
    const std::vector<HmiTrackInfo>& tracks() const { return tracks_; }
    /// Every note-on's duration in file order (zero-velocity ones too).
    const std::vector<int>& note_durations() const { return note_durations_; }
    /// Count of each 0xFE sub-type seen.
    const std::map<int, int>& private_events() const { return private_events_; }

private:
    HmiFile() = default;

    int division_ = 0;
    int rate_ = 0;
    int length_ = 0;
    std::vector<HmiEvent> events_;
    std::vector<HmiTrackInfo> tracks_;
    std::vector<int> note_durations_;
    std::map<int, int> private_events_;
};

}  // namespace skynet::formats
