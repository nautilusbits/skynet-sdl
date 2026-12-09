#pragma once

// Port of SkyNet.Formats/ImgFile.cs: the 12-byte-headed .IMG still images
// (menus, briefing portraits, HUD panels), raw (compression 0) only.

#include <cstdint>
#include <optional>
#include <utility>
#include <vector>

#include "formats/bytes.h"

namespace skynet::formats {

/// Header fields without the pixels.
using ImgHeader = std::tuple<int, int, int, int, int, int>;  // x, y, width,
                                                             // height, compression,
                                                             // record size

/// An .IMG image: a 12-byte header of u16 x, y, width, height, compression,
/// record size, then width * height palette indices, row-major.
class ImgFile {
public:
    static constexpr int header_size = 12;

    /// Header fields without the pixels; nullopt when shorter than the header.
    static std::optional<ImgHeader> read_header(ByteSpan bytes);

    /// Parses an .IMG; nullopt when the header is short, a side is 0, it is
    /// compressed, or the pixels are cut short.
    static std::optional<ImgFile> parse(ByteSpan bytes);

    /// Header +0: screen placement x (not used by the Godot port).
    int x() const { return x_; }
    /// Header +2: screen placement y.
    int y() const { return y_; }
    int width() const { return width_; }
    int height() const { return height_; }
    /// Header +8; always 0 for a parsed file.
    int compression() const { return compression_; }
    /// Header +10: record size, meaning unknown.
    int record_size() const { return record_size_; }
    const std::vector<std::uint8_t>& pixels() const { return pixels_; }

    std::uint8_t at(int x, int y) const {
        return pixels_[static_cast<std::size_t>(y) *
                           static_cast<std::size_t>(width_) +
                       static_cast<std::size_t>(x)];
    }

private:
    ImgFile(int x, int y, int width, int height, int compression,
            int record_size, std::vector<std::uint8_t> pixels)
        : x_(x),
          y_(y),
          width_(width),
          height_(height),
          compression_(compression),
          record_size_(record_size),
          pixels_(std::move(pixels)) {}

    int x_ = 0;
    int y_ = 0;
    int width_ = 0;
    int height_ = 0;
    int compression_ = 0;
    int record_size_ = 0;
    std::vector<std::uint8_t> pixels_;
};

}  // namespace skynet::formats
