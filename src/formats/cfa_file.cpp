#include "formats/cfa_file.h"

#include <algorithm>
#include <utility>

namespace skynet::formats {

bool CfaFile::too_big(std::int64_t width, std::int64_t height,
                      std::int64_t frames, std::int64_t size) {
    const std::int64_t total = width * height * frames;
    return total > max_total_pixels || total > size * max_pixels_per_byte;
}

int CfaFile::hires_frame_count(ByteSpan bytes) {
    if (bytes.size < static_cast<std::size_t>(hires_header) + 8) {
        return 0;
    }
    const std::uint32_t w = read_u32(bytes, 8);
    const std::uint32_t h = read_u32(bytes, 12);
    const std::uint32_t n = read_u32(bytes, 40);
    if (w == 0 || h == 0 || w > 4096 || h > 4096 || n == 0 || n > 64) {
        return 0;
    }
    if (static_cast<std::size_t>(hires_header) + n * 4 > bytes.size) {
        return 0;
    }
    return read_u32(bytes, hires_header) == hires_header + n * 4
               ? static_cast<int>(n)
               : 0;
}

std::optional<CfaFile> CfaFile::parse(ByteSpan bytes) {
    if (is_hires(bytes)) {
        return parse_hires(bytes);
    }
    if (bytes.size < 14) {
        return std::nullopt;
    }

    const int width = read_u16(bytes, 0);
    const int height = read_u16(bytes, 2);
    const int count = bytes[11];
    if (width <= 0 || height <= 0 || width > 2048 || height > 2048 ||
        count <= 0) {
        return std::nullopt;
    }
    if (12 + static_cast<std::size_t>(count) * 2 > bytes.size ||
        too_big(width, height, count, static_cast<std::int64_t>(bytes.size))) {
        return std::nullopt;
    }

    const int npx = width * height;
    const int size = static_cast<int>(bytes.size);
    std::vector<std::vector<std::uint8_t>> frames;
    frames.reserve(static_cast<std::size_t>(count));

    for (int f = 0; f < count; ++f) {
        int src = read_u16(bytes, 12 + f * 2);
        std::vector<std::uint8_t> px(static_cast<std::size_t>(npx), 0);
        int dst = 0;
        while (dst < npx && src < size) {
            const int c = bytes[static_cast<std::size_t>(src++)];
            if (c < 0x80) {
                for (int k = 0; k <= c && dst < npx && src < size; ++k) {
                    px[static_cast<std::size_t>(dst++)] =
                        bytes[static_cast<std::size_t>(src++)];
                }
            } else {
                if (src >= size) {
                    break;
                }
                const std::uint8_t value =
                    bytes[static_cast<std::size_t>(src++)];
                const int n = std::min(c - 0x7F, npx - dst);
                std::fill(px.begin() + dst, px.begin() + dst + n, value);
                dst += n;
            }
        }
        frames.push_back(std::move(px));
    }

    return CfaFile(CfaLayout::Low, width, height, 0, 0, std::move(frames));
}

std::optional<CfaFile> CfaFile::parse_hires(ByteSpan bytes) {
    const int width = static_cast<int>(read_u32(bytes, 8));
    const int height = static_cast<int>(read_u32(bytes, 12));
    const int count = static_cast<int>(read_u32(bytes, 40));
    const std::int64_t size = static_cast<std::int64_t>(bytes.size);
    if (too_big(width, height, count, size)) {
        return std::nullopt;
    }

    std::vector<std::vector<std::uint8_t>> frames;
    frames.reserve(static_cast<std::size_t>(count));
    for (int f = 0; f < count; ++f) {
        std::int64_t src = read_u32(bytes, hires_header + f * 4);
        const std::int64_t stop =
            f + 1 < count
                ? std::min<std::int64_t>(
                      read_u32(bytes, hires_header + (f + 1) * 4), size)
                : size;
        std::vector<std::uint8_t> px(
            static_cast<std::size_t>(width) * static_cast<std::size_t>(height),
            0);
        for (int row = 0; row < height; ++row) {
            int x = 0;
            const int row_base = row * width;
            while (x < width && src + 1 < stop) {
                const int skip = bytes[static_cast<std::size_t>(src)];
                const int n = bytes[static_cast<std::size_t>(src) + 1];
                src += 2;
                x += skip;
                for (int k = 0; k < n && x < width && src < stop; ++k) {
                    px[static_cast<std::size_t>(row_base + x++)] =
                        bytes[static_cast<std::size_t>(src++)];
                }
            }
        }
        frames.push_back(std::move(px));
    }

    return CfaFile(CfaLayout::Hires, width, height,
                   static_cast<int>(read_u32(bytes, 0)),
                   static_cast<int>(read_u32(bytes, 4)), std::move(frames));
}

}  // namespace skynet::formats
