#pragma once

// Port of SkyNet.Game.Tests/Audio/TinySoundFont.cs: a minimal SoundFont 2
// file built in memory, one preset (bank 0, program 0) whose one instrument
// loops a 440 Hz sine over every key. Enough for a synth to sound a note.
//
//   RIFF sfbk - LIST INFO (ifil, isng, INAM)
//             - LIST sdta (smpl: the sine, then 46 zero samples)
//             - LIST pdta (phdr pbag pmod pgen inst ibag imod igen shdr, each
//                          with its terminal)

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <string_view>
#include <vector>

namespace skynet_tests::tiny_sound_font {

using Bytes = std::vector<std::uint8_t>;

constexpr int rate = 22050;
constexpr int period = 50;
constexpr int periods = 40;
constexpr int sample_pad = 46;
constexpr int gen_instrument = 41;
constexpr int gen_sample_id = 53;
constexpr int gen_sample_modes = 54;
constexpr int loop_continuous = 1;
constexpr int mono_sample = 1;
constexpr int root_key = 69;
constexpr double amplitude = 16000.0;

inline Bytes u16(int v) {
    return Bytes{static_cast<std::uint8_t>(v & 0xFF),
                 static_cast<std::uint8_t>((v >> 8) & 0xFF)};
}

inline Bytes u32(std::uint32_t v) {
    Bytes b;
    for (int i = 0; i < 4; ++i) {
        b.push_back(static_cast<std::uint8_t>((v >> (8 * i)) & 0xFF));
    }
    return b;
}

inline Bytes name(std::string_view text, std::size_t size) {
    Bytes b(size, 0);
    for (std::size_t i = 0; i < text.size() && i < size; ++i) {
        b[i] = static_cast<std::uint8_t>(text[i]);
    }
    return b;
}

inline Bytes join(std::initializer_list<Bytes> parts) {
    Bytes out;
    for (const Bytes& p : parts) {
        out.insert(out.end(), p.begin(), p.end());
    }
    return out;
}

inline Bytes chunk(std::string_view id, std::initializer_list<Bytes> parts) {
    const Bytes body = join(parts);
    Bytes out(id.begin(), id.end());
    const Bytes size = u32(static_cast<std::uint32_t>(body.size()));
    out.insert(out.end(), size.begin(), size.end());
    out.insert(out.end(), body.begin(), body.end());
    return out;
}

inline Bytes list(std::string_view type, std::initializer_list<Bytes> chunks) {
    Bytes body(type.begin(), type.end());
    const Bytes rest = join(chunks);
    body.insert(body.end(), rest.begin(), rest.end());
    return chunk("LIST", {body});
}

inline Bytes preset_header(std::string_view text, int program, int bag) {
    return join({name(text, 20), u16(program), u16(0), u16(bag), u32(0), u32(0),
                 u32(0)});
}

inline Bytes sample_header(std::string_view text, int length) {
    const auto len = static_cast<std::uint32_t>(length);
    return join({name(text, 20), u32(0), u32(len), u32(0), u32(len), u32(rate),
                 Bytes{static_cast<std::uint8_t>(root_key), 0}, u16(0),
                 u16(mono_sample)});
}

inline Bytes build() {
    const int length = period * periods;
    Bytes smpl(static_cast<std::size_t>(length + sample_pad) * 2, 0);
    for (int i = 0; i < length; ++i) {
        const auto v = static_cast<std::int16_t>(
            std::sin(2.0 * 3.14159265358979323846 * i / period) * amplitude);
        const auto u = static_cast<std::uint16_t>(v);
        smpl[static_cast<std::size_t>(i) * 2] =
            static_cast<std::uint8_t>(u & 0xFF);
        smpl[static_cast<std::size_t>(i) * 2 + 1] =
            static_cast<std::uint8_t>(u >> 8);
    }

    const Bytes info =
        list("INFO", {chunk("ifil", {u16(2), u16(1)}),
                      chunk("isng", {name("EMU8000", 8)}),
                      chunk("INAM", {name("tiny", 8)})});
    const Bytes sdta = list("sdta", {chunk("smpl", {smpl})});
    const Bytes pdta = list(
        "pdta",
        {chunk("phdr", {preset_header("sine", 0, 0), preset_header("EOP", 0, 1)}),
         chunk("pbag", {u16(0), u16(0), u16(1), u16(0)}),
         chunk("pmod", {Bytes(10, 0)}),
         chunk("pgen", {u16(gen_instrument), u16(0), u16(0), u16(0)}),
         chunk("inst", {name("sine", 20), u16(0), name("EOI", 20), u16(1)}),
         chunk("ibag", {u16(0), u16(0), u16(2), u16(0)}),
         chunk("imod", {Bytes(10, 0)}),
         chunk("igen", {u16(gen_sample_modes), u16(loop_continuous),
                        u16(gen_sample_id), u16(0), u16(0), u16(0)}),
         chunk("shdr", {sample_header("sine", length), Bytes(46, 0)})});
    const Bytes sfbk{'s', 'f', 'b', 'k'};
    return chunk("RIFF", {sfbk, info, sdta, pdta});
}

/// Where chunk `id` starts in `bytes`; bytes.size() when it is not there.
inline std::size_t find_chunk(const Bytes& bytes, const char* id) {
    for (std::size_t at = 0; at + 4 <= bytes.size(); ++at) {
        const auto from = bytes.begin() + static_cast<std::ptrdiff_t>(at);
        if (std::equal(id, id + 4, from)) {
            return at;
        }
    }
    return bytes.size();
}

/// build() with the sample's loop end at 0: a loop of no length, which
/// runs the oscillator off the samples when it plays.
inline Bytes build_empty_loop() {
    // shdr's first record: past the chunk header, name, start, end and loop
    // start.
    constexpr std::size_t loop_end = 8 + 20 + 4 + 4 + 4;
    Bytes bad = build();
    const std::size_t at = find_chunk(bad, "shdr");
    if (at + loop_end + 4 > bad.size()) {
        return bad;
    }
    std::fill_n(bad.begin() + static_cast<std::ptrdiff_t>(at + loop_end), 4,
                std::uint8_t{0});
    return bad;
}

}  // namespace skynet_tests::tiny_sound_font
