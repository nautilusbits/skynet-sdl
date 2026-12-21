#pragma once

// Port of SkyNet.Formats/VidFile.cs: an XnGine movie (.VID: LOGO, OPENING,
// SEQ10..., Future Shock's BEGIN), read one frame at a time.
//
//   header  "VID\0" u8 version (2), u16 frames, u16 width, u16 height, u16 frame ticks,
//           u16 ?   (15 bytes)
//   blocks  u8 type, then:
//     0x02  768 bytes of 6-bit RGB: the palette from here on (the first
//           block; more may follow)
//     0x7C  u16 0, u8 Sound Blaster time constant (166: 11111 Hz), u16 n,
//           n bytes 8-bit PCM
//     0x7D  u16 n, n bytes PCM (the next frame's sound)
//     0x03  u16 extra ticks, a whole frame (RLE: n < 0x80 literals;
//           0x80+n: n x next byte)
//     0x01  u16 extra ticks, changes from pixel 0 (RLE: n < 0x80 literals;
//           0x80+n: skip n)
//     0x04  u16 extra ticks, u16 row, changes from that row (as 0x01)
//     0x00  u16 extra ticks, a whole frame, width x height bytes as they are
//     0x14  the end
//
// RLE ends at a 0 byte or the frame's last pixel; from version 2 on one more
// byte follows changes that reach the last pixel (SKYNET.EXE 0x143ac8). A frame lasts (frame ticks
// + its extra ticks) x 185 samples, its sound block's length exactly: the
// sound and the frames share one clock.

#include <cstdint>
#include <istream>
#include <memory>
#include <string>
#include <vector>

#include "formats/palette.h"

namespace skynet::formats {

class VidFile {
public:
    static constexpr char magic[] = "VID";
    /// Sound samples per tick (a frame of 4 ticks = 740 bytes at 11111 Hz,
    /// 15 fps).
    static constexpr int tick_samples = 185;
    /// The Sound Blaster rate of time constant 166 (1 MHz / (256 - 166));
    /// silent movies keep its clock.
    static constexpr int sample_rate = 11111;

    /// Opens a movie (the stream is owned from here on): the header read and
    /// the blocks scanned once for the sound and the timing; frames are
    /// decoded later by next(). Null when it is not a VID or its blocks do
    /// not parse.
    static std::unique_ptr<VidFile> open(std::unique_ptr<std::istream> stream);

    /// open() on a file; null when it cannot be read.
    static std::unique_ptr<VidFile> open_file(const std::string& path);

    int width() const { return width_; }
    int height() const { return height_; }
    /// Frames in the file (the header's count, less when the blocks end before it).
    int frame_count() const {
        return static_cast<int>(start_ticks_.size()) - 1;
    }
    /// The whole movie's sound: 8-bit unsigned mono PCM at audio_rate();
    /// empty when silent.
    const std::vector<std::uint8_t>& audio() const { return audio_; }
    /// The sound's sample rate; 0 when the movie is silent.
    int audio_rate() const { return audio_rate_; }
    /// The movie's length in seconds (the sum of its frames').
    double seconds() const { return frame_time(frame_count()); }

    /// The frame decoded last; -1 before the first next().
    int frame() const { return frame_; }
    /// The decoded frame: palette indices, width() x height().
    const std::vector<std::uint8_t>& pixels() const { return pixels_; }
    /// The palette the decoded frame shows in (a new object when the movie
    /// changes it).
    const std::shared_ptr<const Palette>& palette() const { return palette_; }

    /// The time frame `frame` shows from, in seconds (frame_count(): the
    /// end).
    double frame_time(int frame) const;

    /// Decodes the next frame (applying the palettes before it); false past
    /// the last one.
    bool next();

private:
    VidFile(std::unique_ptr<std::istream> stream, int version, int width,
            int height,
            std::shared_ptr<const Palette> palette,
            std::vector<long long> start_ticks,
            std::vector<std::uint8_t> audio, int audio_rate);

    std::unique_ptr<std::istream> stream_;
    int version_;
    int width_ = 0;
    int height_ = 0;
    std::shared_ptr<const Palette> palette_;
    std::vector<long long> start_ticks_;
    std::vector<std::uint8_t> audio_;
    int audio_rate_ = 0;
    std::vector<std::uint8_t> pixels_;
    int frame_ = -1;
};

}  // namespace skynet::formats
