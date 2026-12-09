#include "formats/texture_stack.h"

#include <algorithm>
#include <cstring>

namespace skynet::formats {

bool TextureStackRecord::holes() const {
    return std::find(pixels.begin(), pixels.end(), 0) != pixels.end();
}

std::vector<TextureStackRecord> TextureStack::records(int bank, ByteSpan bytes) {
    const std::optional<TextureBank> parsed = TextureBank::parse(bytes);
    if (!parsed) {
        return {};
    }

    std::vector<TextureStackRecord> out;
    out.reserve(parsed->records().size());
    for (std::size_t record = 0; record < parsed->records().size(); ++record) {
        const TextureRecord& rec = parsed->records()[record];
        if (rec.is_empty() || (rec.width == 1 && rec.height == 1)) {
            continue;
        }

        TextureStacked image =
            stacked(bytes, static_cast<int>(record), rec);
        TextureStackRecord entry;
        entry.bank = bank;
        entry.index = static_cast<int>(record);
        entry.width = image.width;
        entry.height = image.height;
        entry.frames = image.frames;
        entry.pixels = std::move(image.pixels);
        entry.ms_per_frame = rec.ms_per_frame;
        entry.sprite = is_sprite(bytes, static_cast<int>(record), rec);
        out.push_back(std::move(entry));
    }
    return out;
}

TextureStacked TextureStack::stacked(ByteSpan bytes, int record,
                                     const TextureRecord& rec) {
    std::vector<TextureRecord> frames;
    if (rec.depth > 1) {
        for (TextureRecord& frame : TextureBank::parse_record_frames(bytes, record)) {
            if (!frame.is_empty()) {
                frames.push_back(std::move(frame));
            }
        }
    }
    if (frames.size() <= 1) {
        return TextureStacked{rec.width, rec.height, 1, rec.pixels};
    }

    int width = 0;
    int height = 0;
    for (const TextureRecord& frame : frames) {
        width = std::max(width, frame.width);
        height = std::max(height, frame.height);
    }

    std::vector<std::uint8_t> pixels(
        static_cast<std::size_t>(width) * static_cast<std::size_t>(height) *
            frames.size(),
        0);
    for (std::size_t k = 0; k < frames.size(); ++k) {
        const TextureRecord& frame = frames[k];
        const int ox = (width - frame.width) / 2;
        const int oy = (height - frame.height) / 2;
        for (int y = 0; y < frame.height; ++y) {
            const std::size_t from = static_cast<std::size_t>(y) *
                                     static_cast<std::size_t>(frame.width);
            const std::size_t to =
                (k * static_cast<std::size_t>(height) +
                 static_cast<std::size_t>(oy + y)) *
                    static_cast<std::size_t>(width) +
                static_cast<std::size_t>(ox);
            std::memcpy(pixels.data() + to, frame.pixels.data() + from,
                        static_cast<std::size_t>(frame.width));
        }
    }
    return TextureStacked{width, height, static_cast<int>(frames.size()),
                          std::move(pixels)};
}

bool TextureStack::is_sprite(ByteSpan bytes, int record,
                             const TextureRecord& rec) {
    const std::size_t ro = static_cast<std::size_t>(28 + record * 20);
    if (ro + 4 > bytes.size) {
        return false;
    }
    const std::int64_t desc = read_u32(bytes, ro);
    if (desc == 0 || desc + 28 > static_cast<std::int64_t>(bytes.size)) {
        return false;
    }

    const int row_gap = read_u16(
        bytes, static_cast<std::size_t>(desc) + 18);
    return row_gap == 0 && !(rec.width == 256 && rec.depth <= 1);
}

}  // namespace skynet::formats
