// Port of SkyNet.Formats/VidFile.cs.

#include "formats/vid_file.h"

#include <algorithm>
#include <cstring>
#include <fstream>
#include <optional>
#include <stdexcept>
#include <utility>

namespace skynet::formats {

namespace {

constexpr int header_size = 15;
constexpr int magic_size = 4;
constexpr int palette_bytes = 768;
constexpr int time_constant_base = 256;
constexpr int sound_blaster_clock = 1'000'000;
constexpr int run_flag = 0x80;
// The largest picture the game shows (its menus' 320 x 200; the hi-res set's
// 640 x 480): a bigger header is no movie.
constexpr int max_width = 640;
constexpr int max_height = 480;
// Sound Blaster rates a movie may name (time constant 166: 11111 Hz).
constexpr int min_rate = 4000;
constexpr int max_rate = 48000;

enum class Block : std::uint8_t {
    Null = 0x00,
    Delta = 0x01,
    Palette = 0x02,
    Key = 0x03,
    DeltaFromRow = 0x04,
    End = 0x14,
    SoundStart = 0x7C,
    Sound = 0x7D,
};

// What 0x80 + n means: a run of one colour (a whole frame) or n pixels left
// as they were (changes).
enum class Fill { Runs, Skips };

enum class Pass { Scan, Decode };

// A truncated file or a block that does not parse (C#: EndOfStream /
// InvalidData).
struct BadVid : std::runtime_error {
    using std::runtime_error::runtime_error;
};

int read_u8(std::istream& in) {
    const int c = in.get();
    if (c == std::char_traits<char>::eof()) {
        throw BadVid("VID ends early");
    }
    return c;
}

int read_u16(std::istream& in) {
    const int lo = read_u8(in);
    return lo | (read_u8(in) << 8);
}

void read_into(std::istream& in, std::uint8_t* to, std::size_t count) {
    in.read(reinterpret_cast<char*>(to), static_cast<std::streamsize>(count));
    if (static_cast<std::size_t>(in.gcount()) != count) {
        throw BadVid("VID ends early");
    }
}

void append(std::istream& in, std::vector<std::uint8_t>& to, int count) {
    const std::size_t at = to.size();
    to.resize(at + static_cast<std::size_t>(count));
    read_into(in, to.data() + at, static_cast<std::size_t>(count));
}

void skip(std::istream& in, int count) {
    in.seekg(count, std::ios::cur);
    if (!in) {
        throw BadVid("VID ends early");
    }
}

std::shared_ptr<const Palette> read_palette(std::istream& in) {
    std::vector<std::uint8_t> raw(palette_bytes);
    read_into(in, raw.data(), raw.size());
    std::optional<Palette> palette = Palette::parse(ByteSpan{raw});
    if (!palette) {
        throw BadVid("VID palette");
    }
    return std::make_shared<const Palette>(std::move(*palette));
}

// RLE into pixels from pos: n < 0x80 copies n bytes; 0x80 + n repeats the
// next byte n times (a whole frame) or skips n pixels (changes); 0 or the
// last pixel ends it.
void rle(std::istream& in, std::vector<std::uint8_t>& pixels, std::size_t pos,
         Fill fill, Pass pass) {
    const std::size_t size = pixels.size();
    while (pos < size) {
        const int code = read_u8(in);
        if (code == 0) {
            return;
        }

        if (code < run_flag) {
            if (static_cast<std::size_t>(code) > size - pos) {
                throw BadVid("VID literal run past the frame");
            }
            read_into(in, pixels.data() + pos, static_cast<std::size_t>(code));
            pos += static_cast<std::size_t>(code);
            continue;
        }

        const std::size_t count =
            std::min(static_cast<std::size_t>(code - run_flag), size - pos);
        if (fill == Fill::Runs) {
            const auto colour = static_cast<std::uint8_t>(read_u8(in));
            if (pass == Pass::Decode) {
                std::fill_n(pixels.begin() + static_cast<std::ptrdiff_t>(pos),
                            count, colour);
            }
        }
        pos += count;
    }
}

// A frame block decoded into pixels (Scan: only walked); its extra ticks,
// nullopt for a block that is no frame.
std::optional<int> video(Block block, std::istream& in,
                         std::vector<std::uint8_t>& pixels, int width,
                         Pass pass) {
    if (block != Block::Key && block != Block::Delta &&
        block != Block::DeltaFromRow) {
        return std::nullopt;
    }

    const int extra = read_u16(in);
    const std::size_t start =
        block == Block::DeltaFromRow
            ? static_cast<std::size_t>(read_u16(in)) *
                  static_cast<std::size_t>(width)
            : 0;
    if (start > pixels.size()) {
        throw BadVid("VID row past the frame");
    }

    rle(in, pixels, start, block == Block::Key ? Fill::Runs : Fill::Skips,
        pass);
    return extra;
}

// Past a block that is no frame and no palette: the sound (read at open) or
// nothing.
void skip_block(Block block, std::istream& in) {
    if (block == Block::SoundStart) {
        skip(in, 3);  // u16 0, u8 time constant
    }

    if (block == Block::SoundStart || block == Block::Sound) {
        skip(in, read_u16(in));
        return;
    }

    if (block != Block::Null) {
        throw BadVid("VID block");
    }
}

struct Scanned {
    std::vector<long long> starts;
    std::vector<std::uint8_t> audio;
    int rate = 0;
};

// The block walk once: each frame's start tick (the last entry is the end)
// and the sound.
Scanned scan(std::istream& in, int width, int height, int frame_ticks) {
    Scanned out;
    out.starts.push_back(0);
    std::vector<std::uint8_t> scratch(static_cast<std::size_t>(width) *
                                      static_cast<std::size_t>(height));
    while (true) {
        const auto block = static_cast<Block>(read_u8(in));
        if (block == Block::End) {
            return out;
        }

        if (block == Block::Palette) {
            skip(in, palette_bytes);
            continue;
        }

        if (block == Block::SoundStart) {
            read_u16(in);
            const int constant = read_u8(in);
            out.rate = sound_blaster_clock / (time_constant_base - constant);
            if (out.rate < min_rate || out.rate > max_rate) {
                throw BadVid("VID sound rate");
            }
            append(in, out.audio, read_u16(in));
            continue;
        }

        if (block == Block::Sound) {
            append(in, out.audio, read_u16(in));
            continue;
        }

        if (const std::optional<int> extra =
                video(block, in, scratch, width, Pass::Scan)) {
            out.starts.push_back(out.starts.back() + frame_ticks + *extra);
            continue;
        }

        skip_block(block, in);
    }
}

}  // namespace

VidFile::VidFile(std::unique_ptr<std::istream> stream, int width, int height,
                 std::shared_ptr<const Palette> palette,
                 std::vector<long long> start_ticks,
                 std::vector<std::uint8_t> audio, int audio_rate)
    : stream_(std::move(stream)),
      width_(width),
      height_(height),
      palette_(std::move(palette)),
      start_ticks_(std::move(start_ticks)),
      audio_(std::move(audio)),
      audio_rate_(audio_rate),
      pixels_(static_cast<std::size_t>(width) *
              static_cast<std::size_t>(height)) {}

std::unique_ptr<VidFile> VidFile::open(std::unique_ptr<std::istream> stream) {
    if (!stream) {
        return nullptr;
    }

    std::istream& in = *stream;
    try {
        char head[magic_size];
        in.read(head, magic_size);
        if (in.gcount() != magic_size) {
            return nullptr;
        }
        read_u8(in);
        const int frames = read_u16(in);
        const int width = read_u16(in);
        const int height = read_u16(in);
        const int ticks = read_u16(in);
        read_u16(in);
        if (std::memcmp(head, magic, magic_size) != 0 || width == 0 ||
            width > max_width || height == 0 || height > max_height ||
            static_cast<Block>(read_u8(in)) != Block::Palette) {
            return nullptr;
        }

        std::shared_ptr<const Palette> palette = read_palette(in);
        Scanned scanned = scan(in, width, height, ticks);
        if (static_cast<int>(scanned.starts.size()) - 1 != frames) {
            return nullptr;
        }

        in.clear();
        in.seekg(header_size, std::ios::beg);
        return std::unique_ptr<VidFile>(new VidFile(
            std::move(stream), width, height, std::move(palette),
            std::move(scanned.starts), std::move(scanned.audio),
            scanned.rate));
    } catch (const BadVid&) {
        return nullptr;
    }
}

std::unique_ptr<VidFile> VidFile::open_file(const std::string& path) {
    auto file = std::make_unique<std::ifstream>(
        std::filesystem::u8path(path), std::ios::binary);
    if (!file->is_open()) {
        return nullptr;
    }
    return open(std::move(file));
}

double VidFile::frame_time(int frame) const {
    const long long ticks =
        start_ticks_[static_cast<std::size_t>(std::clamp(frame, 0,
                                                         frame_count()))];
    return static_cast<double>(ticks) * tick_samples /
           static_cast<double>(sample_rate);
}

bool VidFile::next() {
    if (frame_ + 1 >= frame_count()) {
        return false;
    }

    // The scan at open walked every block: a failure here is a file changed
    // under the movie, which ends it.
    try {
        while (true) {
            const auto block = static_cast<Block>(read_u8(*stream_));
            if (block == Block::Palette) {
                palette_ = read_palette(*stream_);
                continue;
            }

            if (!video(block, *stream_, pixels_, width_, Pass::Decode)) {
                skip_block(block, *stream_);
                continue;
            }

            ++frame_;
            return true;
        }
    } catch (const BadVid&) {
        return false;
    }
}

}  // namespace skynet::formats
