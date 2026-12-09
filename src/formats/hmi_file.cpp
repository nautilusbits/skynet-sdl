#include "formats/hmi_file.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <limits>
#include <utility>

namespace skynet::formats {
namespace {

struct Row {
    std::int64_t key = 0;
    HmiEvent event;
};

struct TrackResult {
    int tick = 0;
    std::string end;
};

bool has_magic(ByteSpan bytes, std::int64_t offset, const char* magic) {
    const auto length = static_cast<std::int64_t>(std::strlen(magic));
    if (offset < 0 || offset + length > static_cast<std::int64_t>(bytes.size)) {
        return false;
    }
    return std::memcmp(bytes.data + offset, magic,
                       static_cast<std::size_t>(length)) == 0;
}

/// Standard MIDI varlen of at most 4 bytes; -1 for a longer one.
int var_len(ByteSpan bytes, std::int64_t& pos) {
    int value = 0;
    int count = 0;
    while (pos < static_cast<std::int64_t>(bytes.size)) {
        if (count == 4) {
            return -1;
        }
        const int c = bytes.data[pos++];
        ++count;
        value = (value << 7) | (c & 0x7F);
        if ((c & 0x80) == 0) {
            break;
        }
    }
    return value;
}

void push(std::vector<Row>& rows, int tick, int kind, int channel,
          int data1, int data2) {
    const int prio = kind == 0x80 ? 1 : kind == 0x90 ? 2 : 0;
    rows.push_back(
        Row{static_cast<std::int64_t>(tick) * 4 + prio,
            HmiEvent{tick, kind, channel, data1, data2}});
}

TrackResult parse_track(ByteSpan bytes, std::int64_t pos, std::int64_t end,
                        std::vector<Row>& rows, std::vector<int>& durations,
                        std::map<int, int>& private_events) {
    int tick = 0;
    int status = 0;
    const auto size = static_cast<std::int64_t>(bytes.size);
    std::int64_t last = -1;
    while (pos < end) {
        if (pos <= last) {
            return TrackResult{tick, "stalled"};
        }
        last = pos;
        const int delta = var_len(bytes, pos);
        if (delta < 0) {
            return TrackResult{tick, "corrupt delta time"};
        }
        // Wraps like the C# int (signed overflow is UB in C++).
        tick = static_cast<int>(static_cast<unsigned>(tick) +
                                static_cast<unsigned>(delta));
        if (pos >= end) {
            break;
        }
        const int c = bytes.data[pos];
        if (c >= 0x80) {
            status = c;
            ++pos;
        }
        if (status == 0xFE) {
            const int sub = pos < end ? bytes.data[pos] : 0;
            private_events[sub] = private_events[sub] + 1;
            if (sub == 0x10) {
                const std::int64_t p = pos + 3;
                pos = p + (p < end ? bytes.data[p] + 5 : 0);
            } else {
                pos += 1 + HmiFile::private_event_length(sub);
            }
            status = 0;
            continue;
        }
        if (status == 0xFF) {
            if (pos >= size) {
                return TrackResult{tick, "truncated meta event"};
            }
            const int meta = bytes.data[pos++];
            const int length = var_len(bytes, pos);
            if (meta == 0x2F) {
                return TrackResult{tick, "end of track"};
            }
            if (length < 0) {
                return TrackResult{tick, "corrupt meta length"};
            }
            if (meta == 0x51 && length == 3) {
                if (pos + 3 > size) {
                    return TrackResult{tick, "truncated tempo"};
                }
                push(rows, tick, 0x51, 0,
                     (bytes.data[pos] << 16) | (bytes.data[pos + 1] << 8) |
                         bytes.data[pos + 2],
                     0);
            }
            pos += length;
            status = 0;
            continue;
        }
        if (status == 0xF0 || status == 0xF7) {
            const int length = var_len(bytes, pos);
            if (length < 0) {
                return TrackResult{tick, "corrupt sysex length"};
            }
            pos += length;
            status = 0;
            continue;
        }
        if (status < 0x80) {
            char why[64];
            std::snprintf(why, sizeof(why), "lost sync (byte %02x)", c);
            return TrackResult{tick, why};
        }

        const int kind = status & 0xF0;
        const int channel = status & 0x0F;
        const int reads = (kind == 0x90 || kind == 0xB0 || kind == 0xE0)
                              ? 2
                              : (kind == 0x80 || kind == 0xC0) ? 1 : 0;
        if (pos + reads > size) {
            return TrackResult{tick, "truncated event"};
        }
        const std::size_t i = static_cast<std::size_t>(pos);
        switch (kind) {
            case 0x80:
                pos += 2;
                push(rows, tick, 0x80, channel, bytes.data[i], 0);
                break;
            case 0x90: {
                const int note = bytes.data[i];
                const int velocity = bytes.data[i + 1];
                pos += 2;
                const int duration = var_len(bytes, pos);
                if (duration < 0) {
                    return TrackResult{tick, "corrupt note duration"};
                }
                durations.push_back(duration);
                if (velocity == 0) {
                    push(rows, tick, 0x80, channel, note, 0);
                } else {
                    push(rows, tick, 0x90, channel, note, velocity);
                    push(rows,
                         static_cast<int>(static_cast<unsigned>(tick) +
                                          static_cast<unsigned>(
                                              std::max(duration, 1))),
                         0x80, channel,
                         note, 0);
                }
                break;
            }
            case 0xA0:
                pos += 2;
                break;
            case 0xB0:
                push(rows, tick, 0xB0, channel, bytes.data[i],
                     bytes.data[i + 1]);
                pos += 2;
                break;
            case 0xC0:
                push(rows, tick, 0xC0, channel, bytes.data[i], 0);
                pos += 1;
                break;
            case 0xD0:
                pos += 1;
                break;
            case 0xE0:
                push(rows, tick, 0xE0, channel,
                     bytes.data[i] | (bytes.data[i + 1] << 7), 0);
                pos += 2;
                break;
            default: {
                char why[64];
                std::snprintf(why, sizeof(why), "unknown status %02x", status);
                return TrackResult{tick, why};
            }
        }
    }
    return TrackResult{tick, "ran off the end"};
}

}  // namespace

int HmiFile::private_event_length(int sub) {
    switch (sub) {
        case 0x10:
            return 2;
        case 0x12:
            return 2;
        case 0x13:
            return 10;
        case 0x14:
            return 2;
        case 0x15:
            return 6;
        default:
            return 0;
    }
}

std::optional<HmiFile> HmiFile::parse(ByteSpan bytes) {
    if (bytes.size < 0x100 || !has_magic(bytes, 0, magic)) {
        return std::nullopt;
    }

    int division = read_u16(bytes, 0xD2);
    int rate = read_u16(bytes, 0xD4);
    if (division <= 0) {
        division = 96;
    }
    if (rate <= 0 || rate > 1000) {
        rate = 120;
    }
    const int track_count =
        std::min<int>(read_u16(bytes, 0xE4), max_tracks);
    const std::int64_t table = read_u32(bytes, 0xE8);
    if (track_count <= 0 || table <= 0 ||
        table + static_cast<std::int64_t>(track_count) * 4 >
            static_cast<std::int64_t>(bytes.size)) {
        return std::nullopt;
    }

    std::vector<std::int64_t> offsets(static_cast<std::size_t>(track_count));
    for (int i = 0; i < track_count; ++i) {
        offsets[static_cast<std::size_t>(i)] =
            read_u32(bytes, static_cast<std::size_t>(table) +
                                static_cast<std::size_t>(i) * 4);
    }
    std::vector<std::int64_t> starts = offsets;
    std::sort(starts.begin(), starts.end());

    std::vector<Row> rows;
    std::vector<int> durations;
    std::map<int, int> private_events;
    std::vector<HmiTrackInfo> tracks;
    std::vector<std::int64_t> seen;
    int length = 0;

    for (std::int64_t offset : offsets) {
        if (std::find(seen.begin(), seen.end(), offset) != seen.end()) {
            continue;
        }
        seen.push_back(offset);
        if (offset <= 0 ||
            offset + 0x60 > static_cast<std::int64_t>(bytes.size) ||
            !has_magic(bytes, offset, track_magic)) {
            continue;
        }

        const std::int64_t pos =
            offset + read_u32(bytes, static_cast<std::size_t>(offset) + 0x57);
        std::int64_t end = static_cast<std::int64_t>(bytes.size);
        for (std::int64_t start : starts) {
            if (start > offset) {
                end = std::min(start, end);
                break;
            }
        }

        const TrackResult result =
            parse_track(bytes, pos, end, rows, durations, private_events);
        HmiTrackInfo info;
        info.offset = static_cast<int>(offset);
        info.event_start =
            static_cast<int>(std::min<std::int64_t>(
                pos, std::numeric_limits<int>::max()));
        info.end_tick = result.tick;
        info.end = result.end;
        tracks.push_back(std::move(info));
        length = std::max(length, result.tick);
    }

    std::stable_sort(rows.begin(), rows.end(),
                     [](const Row& a, const Row& b) {
                         return a.key < b.key;
                     });

    HmiFile song;
    song.division_ = division;
    song.rate_ = rate;
    song.length_ = length;
    song.events_.reserve(rows.size());
    for (const Row& row : rows) {
        song.events_.push_back(row.event);
    }
    song.tracks_ = std::move(tracks);
    song.note_durations_ = std::move(durations);
    song.private_events_ = std::move(private_events);
    return song;
}

}  // namespace skynet::formats
