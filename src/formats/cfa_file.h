#pragma once

// Port of SkyNet.Formats/CfaFile.cs: .CFA cel animations (weapon viewmodels,
// RADCOUNT, the network HUD), low (320x200, byte-stream RLE) and hi-res
// (640x480, row-based) layouts.

#include <cstdint>
#include <optional>
#include <utility>
#include <vector>

#include "formats/bytes.h"

namespace skynet::formats {

enum class CfaLayout {
    /// 320x200 art: u16 width/height, u8 frame count at +11, u16 offsets,
    /// byte-stream RLE frames.
    Low,
    /// 640x480 art (MDMDHRES.BSA WEAPON*.CFA): u32 header of 44 bytes, u32
    /// offsets, row-based frames.
    Hires,
};

/// Frames of width x height palette indices, index 0 transparent. A pixel the
/// stream does not reach stays 0.
class CfaFile {
public:
    static constexpr int hires_header = 44;
    /// Neither encoding expands a byte to more than ~128 pixels.
    static constexpr int max_pixels_per_byte = 128;
    static constexpr int max_total_pixels = 16 * 1024 * 1024;

    /// Frame count when the bytes are the 640x480 layout, else 0.
    static int hires_frame_count(ByteSpan bytes);
    static bool is_hires(ByteSpan bytes) { return hires_frame_count(bytes) > 0; }

    /// Parses either layout; nullopt on a malformed or implausibly large file.
    static std::optional<CfaFile> parse(ByteSpan bytes);

    CfaLayout layout() const { return layout_; }
    int width() const { return width_; }
    int height() const { return height_; }
    /// Hi-res layout +0/+4 (WEAPON00: 37/142, its right/bottom edge on a
    /// 640 x 480 screen); 0 for the low layout.
    int x() const { return x_; }
    int y() const { return y_; }
    /// Per frame, width * height palette indices.
    const std::vector<std::vector<std::uint8_t>>& frames() const {
        return frames_;
    }

private:
    static bool too_big(std::int64_t width, std::int64_t height,
                        std::int64_t frames, std::int64_t size);

    static std::optional<CfaFile> parse_hires(ByteSpan bytes);

    CfaFile(CfaLayout layout, int width, int height, int x, int y,
            std::vector<std::vector<std::uint8_t>> frames)
        : layout_(layout),
          width_(width),
          height_(height),
          x_(x),
          y_(y),
          frames_(std::move(frames)) {}

    CfaLayout layout_;
    int width_ = 0;
    int height_ = 0;
    int x_ = 0;
    int y_ = 0;
    std::vector<std::vector<std::uint8_t>> frames_;
};

}  // namespace skynet::formats
