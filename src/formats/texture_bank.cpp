#include "formats/texture_bank.h"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <limits>
#include <utility>

namespace skynet::formats {
namespace {

std::string ascii_name(ByteSpan bytes) {
    // Godot's get_string_from_ascii stops at the first NUL.
    std::size_t length = 0;
    while (length < bytes.size && bytes[length] != 0) {
        ++length;
    }

    std::size_t first = 0;
    std::size_t last = length;
    const auto space = [](std::uint8_t c) {
        return std::isspace(static_cast<unsigned char>(c)) != 0;
    };
    while (first < last && space(bytes[first])) {
        ++first;
    }
    while (last > first && space(bytes[last - 1])) {
        --last;
    }
    return std::string(reinterpret_cast<const char*>(bytes.data) + first,
                       last - first);
}

}  // namespace

std::optional<TextureBank> TextureBank::parse(ByteSpan bytes) {
    if (bytes.size < static_cast<std::size_t>(min_file_size)) {
        return std::nullopt;
    }

    const int tag = read_u16(bytes, 0);
    if (tag == 0 || tag > max_records) {
        return std::nullopt;
    }

    const std::string name = ascii_name(bytes.slice(2, 16));

    std::vector<TextureRecord> records;
    records.reserve(static_cast<std::size_t>(tag));
    std::int64_t pixels = 0;
    for (int r = 0; r < tag; ++r) {
        // The descriptor-offset field sits at +2 of the record, so the record
        // ends at ro + 18.
        const int ro = 28 + r * 20;
        if (ro + 18 > static_cast<int>(bytes.size)) {
            break;
        }
        if (pixels > max_file_pixels) {
            records.push_back(TextureRecord{});
            continue;
        }

        std::optional<TextureRecord> record = parse_record(bytes, ro);
        if (record) {
            pixels += static_cast<std::int64_t>(record->pixels.size());
            records.push_back(std::move(*record));
        } else {
            records.push_back(TextureRecord{});
        }
    }

    return TextureBank(name, std::move(records));
}

std::optional<TextureRecord> TextureBank::parse_record(ByteSpan bytes, int ro) {
    const std::int64_t desc_offset = read_u32(bytes, static_cast<std::size_t>(ro));
    if (desc_offset == 0) {
        // Flat colour: the palette index is the record's byte +1, i.e. ro - 1.
        TextureRecord flat;
        flat.width = 1;
        flat.height = 1;
        flat.pixels = {bytes[static_cast<std::size_t>(ro - 1)]};
        flat.colour = bytes[static_cast<std::size_t>(ro - 1)];
        return flat;
    }
    if (desc_offset + 28 > static_cast<std::int64_t>(bytes.size)) {
        return std::nullopt;
    }

    const int d = static_cast<int>(desc_offset);
    int width = read_u16(bytes, static_cast<std::size_t>(d) + 4);
    int height = read_u16(bytes, static_cast<std::size_t>(d) + 6);
    const std::int64_t pixel_relative =
        read_u32(bytes, static_cast<std::size_t>(d) + 14);
    int row_gap = read_u16(bytes, static_cast<std::size_t>(d) + 18);
    const int depth = read_u16(bytes, static_cast<std::size_t>(d) + 20);
    const int ms = read_u16(bytes, static_cast<std::size_t>(d) + 22);
    if (width == 0 || height == 0 || width > 1024 || height > 1024) {
        return std::nullopt;
    }

    const std::int64_t pixel_offset = desc_offset + pixel_relative;
    const std::int64_t size = static_cast<std::int64_t>(bytes.size);

    // A 256-wide wall has row gap 0, like a sprite: it is a wall when the raw
    // block fits and the sprite frame table does not make sense.
    if (row_gap == 0 && width == 256 &&
        pixel_offset + static_cast<std::int64_t>(width) * height <= size) {
        const std::int64_t first =
            pixel_offset + 4 <= size
                ? static_cast<std::int64_t>(read_u32(
                      bytes, static_cast<std::size_t>(pixel_offset)))
                : std::numeric_limits<std::int64_t>::max();
        if (depth < 1 || first < depth * 4LL ||
            pixel_offset + first + 4 > size ||
            read_u16(bytes, static_cast<std::size_t>(pixel_offset + first)) !=
                width) {
            row_gap = -1;  // layout A at stride W
        }
    }

    std::vector<std::uint8_t> pixels;
    if (row_gap != 0) {
        // Layout A: wall / terrain rows at stride width + row_gap.
        std::int64_t stride = width + std::max(row_gap, 0);
        std::int64_t span = (height - 1) * stride + width;
        if (pixel_offset + span > size) {
            stride = width;
            span = static_cast<std::int64_t>(width) * height;
            if (pixel_offset + span > size) {
                return std::nullopt;
            }
        }
        pixels.resize(static_cast<std::size_t>(width) *
                      static_cast<std::size_t>(height));
        for (int y = 0; y < height; ++y) {
            std::memcpy(pixels.data() + static_cast<std::size_t>(y) *
                                           static_cast<std::size_t>(width),
                        bytes.data + static_cast<std::size_t>(pixel_offset +
                                                              y * stride),
                        static_cast<std::size_t>(width));
        }
    } else {
        // Layout B: sprite. Frame offset table, frame 0 only.
        if (depth < 1 || pixel_offset + depth * 4LL + 4 > size) {
            return std::nullopt;
        }
        const std::size_t p = static_cast<std::size_t>(pixel_offset);
        const std::int64_t first_offset = read_u32(bytes, p);
        const std::int64_t next_offset =
            depth >= 2 ? read_u32(bytes, p + 4) : size - pixel_offset;
        if (first_offset < depth * 4LL || next_offset <= first_offset) {
            return std::nullopt;
        }
        if (pixel_offset + next_offset > size) {
            return std::nullopt;
        }
        int frame_width = 0;
        int frame_height = 0;
        std::optional<std::vector<std::uint8_t>> frame = decode_frame(
            bytes, pixel_offset + first_offset, pixel_offset + next_offset,
            frame_width, frame_height);
        if (!frame) {
            return std::nullopt;
        }
        width = frame_width;
        height = frame_height;
        pixels = std::move(*frame);
    }

    TextureRecord record;
    record.width = width;
    record.height = height;
    record.pixels = std::move(pixels);
    record.depth = depth;
    record.ms_per_frame = ms;
    record.colour = bytes[static_cast<std::size_t>(ro - 1)];
    return record;
}

std::optional<std::vector<std::uint8_t>> TextureBank::decode_frame(
    ByteSpan bytes, std::int64_t start, std::int64_t end, int& width,
    int& height) {
    width = 0;
    height = 0;
    if (start + 4 > static_cast<std::int64_t>(bytes.size)) {
        return std::nullopt;
    }

    const std::size_t frame_start = static_cast<std::size_t>(start);
    const int frame_width = read_u16(bytes, frame_start);
    const int frame_height = read_u16(bytes, frame_start + 2);
    if (frame_width == 0 || frame_height == 0 || frame_width > 1024 ||
        frame_height > 1024) {
        return std::nullopt;
    }

    const std::int64_t data_offset = start + 4;
    const std::int64_t data_size = end - data_offset;
    if (data_offset + data_size > static_cast<std::int64_t>(bytes.size) ||
        data_size <= 0) {
        return std::nullopt;
    }

    std::vector<std::uint8_t> pixels(
        static_cast<std::size_t>(frame_width) *
        static_cast<std::size_t>(frame_height));
    if (data_size == static_cast<std::int64_t>(frame_height) *
                         (frame_width + 2)) {
        for (int y = 0; y < frame_height; ++y) {
            std::memcpy(
                pixels.data() + static_cast<std::size_t>(y) *
                                    static_cast<std::size_t>(frame_width),
                bytes.data + static_cast<std::size_t>(
                                 data_offset + y * (frame_width + 2) + 2),
                static_cast<std::size_t>(frame_width));
        }
    } else {
        std::optional<std::vector<std::uint8_t>> sparse = decode_sparse_rows(
            bytes.slice(static_cast<std::size_t>(data_offset),
                        static_cast<std::size_t>(data_size)),
            frame_width, frame_height);
        if (!sparse) {
            return std::nullopt;
        }
        pixels = std::move(*sparse);
    }

    width = frame_width;
    height = frame_height;
    return pixels;
}

std::optional<std::vector<std::uint8_t>> TextureBank::decode_sparse_rows(
    ByteSpan src, int width, int height) {
    std::vector<std::uint8_t> dst(static_cast<std::size_t>(width) *
                                  static_cast<std::size_t>(height), 0);
    // The C# keeps `s` across rows; a run reaching past width carries into the
    // next row's source position.
    std::int64_t s = 0;
    for (int y = 0; y < height; ++y) {
        int x = 0;
        const std::size_t row = static_cast<std::size_t>(y) *
                                static_cast<std::size_t>(width);
        while (x < width) {
            if (s + 2 > static_cast<std::int64_t>(src.size)) {
                return std::nullopt;
            }
            const int transparent = src[static_cast<std::size_t>(s)];
            const int opaque = src[static_cast<std::size_t>(s) + 1];
            s += 2;
            x += transparent;
            if (s + opaque > static_cast<std::int64_t>(src.size)) {
                return std::nullopt;
            }
            if (opaque > 0 && x < width) {
                const int n = std::min(opaque, width - x);
                std::memcpy(dst.data() + row + static_cast<std::size_t>(x),
                            src.data + static_cast<std::size_t>(s),
                            static_cast<std::size_t>(n));
            }
            s += opaque;
            x += opaque;
        }
    }
    return dst;
}

std::vector<TextureRecord> TextureBank::parse_record_frames(ByteSpan bytes,
                                                            int record_id) {
    if (bytes.size < static_cast<std::size_t>(min_file_size)) {
        return {};
    }

    const int tag = read_u16(bytes, 0);
    if (record_id < 0 || record_id >= tag) {
        return {};
    }

    const int ro = 28 + record_id * 20;
    if (ro + 20 > static_cast<int>(bytes.size)) {
        return {};
    }

    const std::int64_t desc_offset = read_u32(bytes, static_cast<std::size_t>(ro));
    if (desc_offset == 0 ||
        desc_offset + 28 > static_cast<std::int64_t>(bytes.size)) {
        return {};
    }

    const int d = static_cast<int>(desc_offset);
    const std::int64_t pixel_offset =
        desc_offset + read_u32(bytes, static_cast<std::size_t>(d) + 14);
    const int row_gap = read_u16(bytes, static_cast<std::size_t>(d) + 18);
    const int depth = read_u16(bytes, static_cast<std::size_t>(d) + 20);
    const int ms = read_u16(bytes, static_cast<std::size_t>(d) + 22);

    if (row_gap != 0) {
        std::optional<TextureRecord> single = parse_record(bytes, ro);
        if (!single) {
            return {};
        }
        return {std::move(*single)};
    }

    const std::int64_t size = static_cast<std::int64_t>(bytes.size);
    if (depth < 1 || pixel_offset + depth * 4LL > size) {
        return {};
    }

    std::vector<TextureRecord> frames;
    std::int64_t attempted = 0;
    const std::size_t p = static_cast<std::size_t>(pixel_offset);
    for (int k = 0; k < std::min(depth, max_sprite_frames); ++k) {
        const std::int64_t offset = read_u32(bytes, p + static_cast<std::size_t>(k) * 4);
        const std::int64_t next =
            k + 1 < depth
                ? static_cast<std::int64_t>(
                      read_u32(bytes, p + static_cast<std::size_t>(k + 1) * 4))
                : size - pixel_offset;
        if (offset < depth * 4LL || next <= offset) {
            continue;
        }
        if (pixel_offset + next > size) {
            continue;
        }

        const std::int64_t start = pixel_offset + offset;
        if (start + 4 > size) {
            continue;
        }
        const int frame_width = read_u16(bytes, static_cast<std::size_t>(start));
        const int frame_height =
            read_u16(bytes, static_cast<std::size_t>(start) + 2);
        if (frame_width == 0 || frame_height == 0 || frame_width > 1024 ||
            frame_height > 1024) {
            continue;
        }

        const std::int64_t data_size =
            pixel_offset + next - (start + 4);
        if (data_size <= 0) {
            continue;
        }
        attempted += static_cast<std::int64_t>(frame_width) * frame_height;
        if (attempted > max_frames_pixels) {
            break;
        }

        int frame_pixels_width = 0;
        int frame_pixels_height = 0;
        std::optional<std::vector<std::uint8_t>> pixels =
            decode_frame(bytes, start, pixel_offset + next,
                         frame_pixels_width, frame_pixels_height);
        if (pixels) {
            TextureRecord record;
            record.width = frame_pixels_width;
            record.height = frame_pixels_height;
            record.pixels = std::move(*pixels);
            record.depth = depth;
            record.ms_per_frame = ms;
            record.colour = bytes[static_cast<std::size_t>(ro - 1)];
            frames.push_back(std::move(record));
        }
    }
    return frames;
}

}  // namespace skynet::formats
