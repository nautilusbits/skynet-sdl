// The MeltySynth port (src/audio/meltysynth) against C# MeltySynth
// 2.4.1: a short sequence through SoundFontSynth over the tiny .sf2 gives
// the C# synth's samples, and a damaged .sf2 throws instead of reading off
// its buffers, when it loads and when it plays.

#include "support/test_support.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <initializer_list>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "formats/hmi_file.h"
#include "audio/soundfont_synth.h"
#include "audio/tiny_sound_font.h"

namespace skynet_tests {

namespace {

using skynet::formats::HmiEvent;
using skynet::audio::SoundFontSynth;
using Bytes = std::vector<std::uint8_t>;

constexpr int rate = 44100;
constexpr int song_ticks = 60;
constexpr int ticks_per_second = 120;
/// Frames a damaged font renders before it counts as playing.
constexpr std::size_t probe_frames = 256;
/// A chunk's id and size.
constexpr std::size_t chunk_header = 8;

/// Pan, chorus, modulation, a second channel, a bend and the release.
std::vector<HmiEvent> sequence() {
    return {
        {0, 0xC0, 0, 0, 0},      {0, 0xB0, 0, 10, 20},  {0, 0xB0, 0, 93, 90},
        {0, 0xB0, 0, 1, 80},     {0, 0x90, 0, 69, 110}, {6, 0x90, 1, 64, 70},
        {12, 0xE0, 1, 12000, 0}, {30, 0x80, 0, 69, 0},  {36, 0x80, 1, 64, 0},
    };
}

std::vector<float> render(const Bytes& sf2, std::size_t frames) {
    SoundFontSynth synth(SoundFontSynth::parse(sf2), rate);
    synth.set_loop(false);
    synth.play(sequence(), song_ticks, ticks_per_second);
    std::vector<float> stereo(frames * 2);
    synth.render(stereo.data(), stereo.size());
    return stereo;
}

/// C# MeltySynth 2.4.1 (MasterVolume 1.25, the game's SoundFontSynth clock)
/// over the same events and tiny .sf2: interleaved sample index, value. The
/// port matched it bit for bit there, and on GeneralUser GS and FluidR3 GM
/// over T200.HMI.
void matches_csharp_meltysynth() {
    struct Ref {
        std::size_t index;
        float value;
    };
    const Ref refs[] = {
        {100, 0.000768696016f},    {1001, 0.0523772873f},
        {8821, -0.0267560221f},    {16000, 0.291400969f},
        {26001, -0.0800411031f},   {40000, -0.00937774871f},
        {60001, -0.00709855417f},  {88198, -0.0005555104f},
    };
    const std::vector<float> s = render(tiny_sound_font::build(), rate);
    for (const Ref& r : refs) {
        CHECK(std::fabs(s[r.index] - r.value) <= 1.0e-6f);
    }
}

/// A font like the tiny one, built to order: the ifil chunk's size, the
/// sample's rate, generators added to every instrument zone, and how many
/// preset and instrument zones there are (each preset zone plays the one
/// instrument, each instrument zone the one sample).
struct Spec {
    int ifil_size = 4;
    int sample_rate = tiny_sound_font::rate;
    std::vector<std::pair<int, int>> gens;
    int preset_zones = 1;
    int instrument_zones = 1;
    /// The sample's loop; -1 for the whole sample.
    int loop_start = -1;
    int loop_end = -1;
};

void append(Bytes& to, const Bytes& from) {
    to.insert(to.end(), from.begin(), from.end());
}

Bytes raw_chunk(const char* id, const Bytes& body) {
    Bytes out(id, id + 4);
    append(out, tiny_sound_font::u32(static_cast<std::uint32_t>(body.size())));
    append(out, body);
    return out;
}

Bytes pair16(int a, int b) {
    Bytes out = tiny_sound_font::u16(a);
    append(out, tiny_sound_font::u16(b));
    return out;
}

Bytes build(const Spec& spec) {
    namespace t = tiny_sound_font;
    const int length = t::period * t::periods;
    const Bytes tiny = t::build();
    const std::size_t smpl_at = t::find_chunk(tiny, "smpl") + chunk_header;
    const Bytes smpl(tiny.begin() + static_cast<std::ptrdiff_t>(smpl_at),
                     tiny.begin() + static_cast<std::ptrdiff_t>(
                                        smpl_at + (length + t::sample_pad) * 2));

    Bytes ifil = pair16(2, 1);
    ifil.resize(static_cast<std::size_t>(spec.ifil_size), 0);
    Bytes info{'I', 'N', 'F', 'O'};
    append(info, raw_chunk("ifil", ifil));
    append(info, raw_chunk("INAM", t::name("spec", 8)));

    Bytes sdta{'s', 'd', 't', 'a'};
    append(sdta, raw_chunk("smpl", smpl));

    Bytes pbag;
    Bytes pgen;
    for (int i = 0; i < spec.preset_zones; ++i) {
        append(pbag, pair16(i, 0));
        append(pgen, pair16(t::gen_instrument, 0));
    }
    append(pbag, pair16(spec.preset_zones, 0));
    append(pgen, Bytes(4, 0));

    Bytes ibag;
    Bytes igen;
    const int per_zone = static_cast<int>(spec.gens.size()) + 2;
    for (int i = 0; i < spec.instrument_zones; ++i) {
        append(ibag, pair16(i * per_zone, 0));
        for (const auto& [type, value] : spec.gens) {
            append(igen, pair16(type, value));
        }
        append(igen, pair16(t::gen_sample_modes, t::loop_continuous));
        append(igen, pair16(t::gen_sample_id, 0));
    }
    append(ibag, pair16(spec.instrument_zones * per_zone, 0));
    append(igen, Bytes(4, 0));

    const auto len = static_cast<std::uint32_t>(length);
    const std::uint32_t loop_start =
        spec.loop_start < 0 ? 0u : static_cast<std::uint32_t>(spec.loop_start);
    const std::uint32_t loop_end =
        spec.loop_end < 0 ? len : static_cast<std::uint32_t>(spec.loop_end);
    const Bytes sample = t::join(
        {t::name("sine", 20), t::u32(0), t::u32(len),
         t::u32(loop_start), t::u32(loop_end),
         t::u32(static_cast<std::uint32_t>(spec.sample_rate)),
         Bytes{static_cast<std::uint8_t>(t::root_key), 0}, t::u16(0),
         t::u16(t::mono_sample)});

    Bytes pdta{'p', 'd', 't', 'a'};
    append(pdta, raw_chunk("phdr", t::join({t::preset_header("p", 0, 0),
                                            t::preset_header(
                                                "EOP", 0, spec.preset_zones)})));
    append(pdta, raw_chunk("pbag", pbag));
    append(pdta, raw_chunk("pmod", Bytes(10, 0)));
    append(pdta, raw_chunk("pgen", pgen));
    append(pdta, raw_chunk("inst", t::join({t::name("i", 20), t::u16(0),
                                            t::name("EOI", 20),
                                            t::u16(spec.instrument_zones)})));
    append(pdta, raw_chunk("ibag", ibag));
    append(pdta, raw_chunk("imod", Bytes(10, 0)));
    append(pdta, raw_chunk("igen", igen));
    append(pdta, raw_chunk("shdr", t::join({sample, Bytes(46, 0)})));

    Bytes body{'s', 'f', 'b', 'k'};
    append(body, raw_chunk("LIST", info));
    append(body, raw_chunk("LIST", sdta));
    append(body, raw_chunk("LIST", pdta));
    return raw_chunk("RIFF", body);
}

/// The message `sf2` is refused with; empty when it loads.
std::string refusal(const Bytes& sf2) {
    try {
        SoundFontSynth::parse(sf2);
        return {};
    } catch (const std::exception& e) {
        return e.what();
    }
}

bool runs_past(const Bytes& sf2) {
    return refusal(sf2).find("runs past") != std::string::npos;
}

/// RIFF sfbk holding `lists` (each a LIST body), then `tail`.
Bytes riff(std::initializer_list<Bytes> lists, const Bytes& tail = {}) {
    Bytes body{'s', 'f', 'b', 'k'};
    for (const Bytes& l : lists) {
        append(body, raw_chunk("LIST", l));
    }
    append(body, tail);
    return raw_chunk("RIFF", body);
}

/// A sub-chunk header claiming `size` bytes, with none behind it.
Bytes claim(const char* id, std::uint32_t size) {
    Bytes out(id, id + 4);
    append(out, tiny_sound_font::u32(size));
    return out;
}

Bytes with(const char* type, std::initializer_list<Bytes> parts) {
    Bytes out(type, type + 4);
    for (const Bytes& p : parts) {
        append(out, p);
    }
    return out;
}

/// A sub-chunk claiming more than the file, or more than its LIST, is
/// refused before anything is sized from it (a 16 MB claim here, 2 GB in
/// a hostile file).
void oversized_chunks_are_refused() {
    constexpr std::uint32_t huge = 0x01000000;
    constexpr std::uint32_t past_list = 40;
    const Bytes info = with("INFO", {raw_chunk("ifil", Bytes(4, 0))});
    const Bytes sdta = with("sdta", {raw_chunk("smpl", Bytes(16, 0))});

    CHECK(runs_past(riff({with("INFO", {claim("INAM", huge)})})));
    CHECK(runs_past(riff({info, with("sdta", {claim("smpl", huge)})})));
    for (const char* id :
         {"phdr", "pbag", "pgen", "inst", "ibag", "igen", "shdr", "pmod"}) {
        CHECK(runs_past(riff({info, sdta, with("pdta", {claim(id, huge)})})));
        // Past its LIST, though inside the file.
        CHECK(runs_past(riff({info, sdta, with("pdta", {claim(id, past_list)})},
                             Bytes(64, 0))));
    }
}

/// ifil is skipped by its size, as every sub-chunk is.
void info_chunks_skip_their_size() {
    Spec spec;
    spec.ifil_size = 6;
    CHECK(refusal(build(spec)).empty());
}

void zero_sample_rate_is_refused() {
    Spec spec;
    CHECK(refusal(build(spec)).empty());
    spec.sample_rate = 0;
    CHECK(!refusal(build(spec)).empty());
}

/// Preset zones times instrument zones beyond a million: refused at load.
void too_many_regions_are_refused() {
    Spec spec;
    spec.preset_zones = 1100;
    spec.instrument_zones = 1000;
    CHECK(!refusal(build(spec)).empty());

    // 300 x 300 pairs in one preset: past its cap of 65536.
    spec.preset_zones = 300;
    spec.instrument_zones = 300;
    CHECK(!refusal(build(spec)).empty());
    spec.preset_zones = 256;
    spec.instrument_zones = 256;
    CHECK(refusal(build(spec)).empty());
}

/// SF2 indexes every pdta record with a WORD: a list of more than 65536
/// plus the terminator is refused before it is read. The modulator lists
/// are only skipped: not capped (as in C#).
void record_lists_are_word_sized() {
    constexpr std::size_t bag_record = 4;
    constexpr std::size_t modulator_record = 10;
    const Bytes info = with("INFO", {raw_chunk("ifil", Bytes(4, 0))});
    const Bytes sdta = with("sdta", {raw_chunk("smpl", Bytes(16, 0))});
    const auto list = [&](const char* id, std::size_t bytes) {
        const Bytes pdta = with("pdta", {raw_chunk(id, Bytes(bytes, 0))});
        return riff({info, sdta, pdta});
    };
    const auto too_many = [](const std::string& why) {
        return why == "SoundFont: too many records";
    };
    CHECK(too_many(refusal(list("ibag", 65538 * bag_record))));
    CHECK(!too_many(refusal(list("ibag", 65537 * bag_record))));
    const std::string skipped = refusal(list("pmod", 65538 * modulator_record));
    CHECK(skipped.find("too many") == std::string::npos);
}

/// A note over 65536 region pairs starts no more voices than the synth
/// has (each start used to run, stealing the one before).
void a_note_starts_at_most_the_voices() {
    Spec spec;
    spec.preset_zones = 256;
    spec.instrument_zones = 256;
    const Bytes sf2 = build(spec);
    CHECK(refusal(sf2).empty());
    if (!refusal(sf2).empty()) {
        return;
    }

    SoundFontSynth synth(SoundFontSynth::parse(sf2), rate);
    synth.set_loop(false);
    synth.play(sequence(), song_ticks, ticks_per_second);
    std::vector<float> stereo(probe_frames * 2);
    const auto from = std::chrono::steady_clock::now();
    synth.render(stereo.data(), stereo.size());
    const auto took = std::chrono::steady_clock::now() - from;
    CHECK(took < std::chrono::milliseconds(5));
}

/// The rendered samples stay within +-8 (here a gain of some 700 from the
/// lowest attenuation the port keeps).
void samples_are_held_to_8() {
    constexpr int attenuation = 48;
    constexpr int lowest = 0x10000 - 1440;
    Spec spec;
    spec.gens = {{attenuation, lowest}};
    const std::vector<float> s = render(build(spec), rate / 2);
    float peak = 0.0f;
    for (float v : s) {
        peak = std::max(peak, std::fabs(v));
    }
    CHECK(peak > 1.0f);
    CHECK(peak <= 8.0f);
}

/// An 8-sample loop stepped 16 samples a frame (the sample at 16 x the
/// output rate) wraps as often as it needs, inside the loop.
void short_loop_at_high_pitch_plays() {
    Spec spec;
    spec.sample_rate = rate * 16;
    spec.loop_start = 100;
    spec.loop_end = 108;
    std::vector<float> s;
    try {
        s = render(build(spec), rate / 2);
    } catch (const std::exception&) {
        CHECK(false);
        return;
    }
    float peak = 0.0f;
    for (float v : s) {
        peak = std::max(peak, std::fabs(v));
    }
    CHECK(peak > 0.0f);
}

/// Out-of-range attenuation or Q made the gain infinite and the mix NaN
/// for good: each is held to the SF2 range and the output stays finite.
void wild_gains_stay_finite() {
    constexpr int attenuation = 48;
    constexpr int filter_q = 9;
    constexpr int most_negative = 0x8000;
    for (int gen : {attenuation, filter_q}) {
        Spec spec;
        spec.gens = {{gen, most_negative}};
        const std::vector<float> s = render(build(spec), rate);
        bool finite = true;
        for (float v : s) {
            finite = finite && std::isfinite(v);
        }
        CHECK(finite);
    }
}

/// Parses `sf2` and plays it a little; false when either throws.
bool loads_and_plays(const Bytes& sf2) {
    try {
        render(sf2, probe_frames);
        return true;
    } catch (const std::exception&) {
        return false;
    }
}

/// Every cut, and every byte but the sample data's set to 0 and 0xFF: each
/// throws or plays, none reads past a buffer (the run would crash).
void damaged_files_fail_safely() {
    const Bytes good = tiny_sound_font::build();
    CHECK(loads_and_plays(good));

    int failed = 0;
    for (std::size_t cut = 0; cut < good.size(); ++cut) {
        const Bytes part(good.begin(), good.begin() + cut);
        failed += loads_and_plays(part) ? 0 : 1;
    }
    CHECK_EQ(static_cast<int>(good.size()), failed);

    // The samples only change the sound: skipped, they keep the run short.
    const std::size_t smpl = tiny_sound_font::find_chunk(good, "smpl");
    CHECK(smpl < good.size());
    const std::size_t wave_from = smpl + chunk_header;
    const std::size_t wave_to =
        wave_from + static_cast<std::size_t>(tiny_sound_font::period *
                                                 tiny_sound_font::periods +
                                             tiny_sound_font::sample_pad) * 2;
    for (std::size_t at = 0; at < good.size(); ++at) {
        if (at >= wave_from && at < wave_to) {
            continue;
        }
        for (std::uint8_t value : {std::uint8_t{0x00}, std::uint8_t{0xFF}}) {
            Bytes bad = good;
            bad[at] = value;
            loads_and_plays(bad);
        }
    }
}

/// A loop of no length plays as no loop: the sample to its end (C#
/// MeltySynth ran the oscillator off the samples and threw).
void empty_loop_plays_unlooped() {
    std::vector<float> s;
    try {
        s = render(tiny_sound_font::build_empty_loop(), rate / 2);
    } catch (const std::exception&) {
        CHECK(false);
        return;
    }
    float peak = 0.0f;
    for (float v : s) {
        peak = std::max(peak, std::fabs(v));
    }
    CHECK(peak > 0.0f);
}

void rate_out_of_range_throws() {
    const auto font = SoundFontSynth::parse(tiny_sound_font::build());
    CHECK_THROWS(SoundFontSynth(font, 15999));
    CHECK_THROWS(SoundFontSynth(font, 192001));
    CHECK_THROWS(SoundFontSynth(font, 0));
}

}  // namespace

TEST_SUITE("meltysynth") {

TEST_CASE("meltysynth: matches csharp meltysynth") {
    matches_csharp_meltysynth();
}

TEST_CASE("meltysynth: damaged files fail safely") {
    damaged_files_fail_safely();
}

TEST_CASE("meltysynth: empty loop plays unlooped") {
    empty_loop_plays_unlooped();
}

TEST_CASE("meltysynth: rate out of range throws") {
    rate_out_of_range_throws();
}

TEST_CASE("meltysynth: oversized chunks are refused") {
    oversized_chunks_are_refused();
}

TEST_CASE("meltysynth: info chunks skip their size") {
    info_chunks_skip_their_size();
}

TEST_CASE("meltysynth: zero sample rate is refused") {
    zero_sample_rate_is_refused();
}

TEST_CASE("meltysynth: too many regions are refused") {
    too_many_regions_are_refused();
}

TEST_CASE("meltysynth: a note starts at most the voices") {
    a_note_starts_at_most_the_voices();
}

TEST_CASE("meltysynth: record lists are word sized") {
    record_lists_are_word_sized();
}

TEST_CASE("meltysynth: samples are held to 8") {
    samples_are_held_to_8();
}

TEST_CASE("meltysynth: short loop at high pitch plays") {
    short_loop_at_high_pitch_plays();
}

TEST_CASE("meltysynth: wild gains stay finite") {
    wild_gains_stay_finite();
}

}  // TEST_SUITE

}  // namespace skynet_tests
