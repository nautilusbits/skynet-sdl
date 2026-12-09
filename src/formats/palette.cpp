#include "formats/palette.h"

#include <limits>
#include <utility>

namespace skynet::formats {

std::optional<Palette> Palette::parse(ByteSpan bytes) {
    if (bytes.size < raw_size) {
        return std::nullopt;
    }

    const std::size_t offset = bytes.size == raw_size
                                   ? 0
                                   : bytes.size == raw_size + 8 ? 8 : bytes.size - raw_size;
    const ByteSpan src = bytes.slice(offset, raw_size);

    bool six_bit = true;
    for (std::size_t i = 0; i < raw_size; ++i) {
        if (src[i] > 63) {
            six_bit = false;
            break;
        }
    }

    std::vector<std::uint8_t> rgb(raw_size);
    for (std::size_t i = 0; i < raw_size; ++i) {
        rgb[i] = six_bit
                     ? static_cast<std::uint8_t>((src[i] << 2) | (src[i] >> 4))
                     : src[i];
    }
    return Palette(std::move(rgb), six_bit);
}

std::uint32_t Palette::argb(int index, bool transparent_zero) const {
    const std::uint32_t a =
        transparent_zero && index == 0 ? 0u : 0xFFu;
    return (a << 24) | (static_cast<std::uint32_t>(r(index)) << 16) |
           (static_cast<std::uint32_t>(g(index)) << 8) |
           static_cast<std::uint32_t>(b(index));
}

std::optional<HazeTable> HazeTable::parse(ByteSpan bytes) {
    if (bytes.size != size) {
        return std::nullopt;
    }
    return HazeTable(bytes.to_vector());
}

int HazeTable::nearest(int r, int g, int b, const Palette& made,
                       const Palette& used) {
    int best = haze_index;
    int best_distance = std::numeric_limits<int>::max();
    for (int j = 1; j < 256; ++j) {
        if (made.r(j) != used.r(j) || made.g(j) != used.g(j) ||
            made.b(j) != used.b(j)) {
            continue;
        }
        const int dr = static_cast<int>(used.r(j)) - r;
        const int dg = static_cast<int>(used.g(j)) - g;
        const int db = static_cast<int>(used.b(j)) - b;
        const int d = dr * dr + dg * dg + db * db;
        if (d < best_distance) {
            best = j;
            best_distance = d;
        }
    }
    return best;
}

HazeTable HazeTable::repoint(const Palette& made, const Palette& used) const {
    std::uint8_t to[256];
    bool same = true;
    for (int k = 0; k < 256; ++k) {
        to[k] = static_cast<std::uint8_t>(k);
        if (made.r(k) == used.r(k) && made.g(k) == used.g(k) &&
            made.b(k) == used.b(k)) {
            continue;
        }
        same = false;
        to[k] = static_cast<std::uint8_t>(
            nearest(made.r(k), made.g(k), made.b(k), made, used));
    }

    if (same) {
        return *this;
    }

    std::vector<std::uint8_t> table(size);
    for (std::size_t i = 0; i < table.size(); ++i) {
        table[i] = to[table_[i]];
    }
    return HazeTable(std::move(table));
}

}  // namespace skynet::formats
