// Port of SkyNet.Game.Tests/Audio/SoundFontSynthTests.cs and MusicTests'
// BadSoundFontFallsBackToOriginal: MUSIC = SOUNDFONT (issue #70), the HMI
// events as MIDI messages, the synth over a tiny .sf2, the .sf2 files found in
// the soundfonts folder, and a bad .sf2 leaving the port's synth.

#include "support/test_support.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <optional>
#include <random>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "retroeng/audio/mixer.h"
#include "formats/hmi_file.h"
#include "audio/music_player.h"
#include "audio/sound_fonts.h"
#include "audio/soundfont_synth.h"
#include "audio/tiny_sound_font.h"

namespace skynet_tests {

namespace {

namespace fs = std::filesystem;
using skynet::formats::HmiEvent;
using skynet::audio::MidiMessage;
using skynet::audio::MusicPlayer;
using skynet::audio::SoundFonts;
using skynet::audio::SoundFontSynth;
using Bytes = std::vector<std::uint8_t>;

constexpr int rate = 44100;
/// The bytes a corrupt .sf2 keeps (C#: the first 100).
constexpr std::size_t corrupt_bytes = 100;

/// A fresh folder in the temp directory, removed at the end.
class TempDir {
public:
    TempDir() {
        std::random_device seed;
        path_ = fs::temp_directory_path() /
                ("skynet-sf2-tests-" + std::to_string(seed()));
    }
    ~TempDir() {
        std::error_code error;
        fs::remove_all(path_, error);
    }
    TempDir(const TempDir&) = delete;
    TempDir& operator=(const TempDir&) = delete;

    std::string str() const { return path_.u8string(); }
    fs::path operator/(const std::string& name) const { return path_ / name; }
    void make(const std::string& sub = {}) const {
        fs::create_directories(sub.empty() ? path_ : path_ / sub);
    }

private:
    fs::path path_;
};

void write(const fs::path& path, const Bytes& bytes) {
    std::ofstream out(path, std::ios::binary);
    out.write(reinterpret_cast<const char*>(bytes.data()),
              static_cast<std::streamsize>(bytes.size()));
}

Bytes corrupt() {
    Bytes bytes = tiny_sound_font::build();
    bytes.resize(corrupt_bytes);
    return bytes;
}

void events_map_to_midi() {
    struct Case {
        int kind, ch, d1, d2, command, m1, m2;
    };
    const Case cases[] = {
        {0x90, 3, 60, 100, 0x90, 60, 100}, {0x90, 9, 36, 120, 0x90, 36, 120},
        {0x80, 3, 60, 0, 0x80, 60, 0},     {0xC0, 2, 40, 0, 0xC0, 40, 0},
        {0xB0, 1, 7, 90, 0xB0, 7, 90},     {0xB0, 1, 11, 64, 0xB0, 11, 64},
        {0xB0, 1, 120, 0, 0xB0, 120, 0},   {0xB0, 1, 121, 0, 0xB0, 121, 0},
        {0xB0, 1, 123, 0, 0xB0, 123, 0},   {0xB0, 1, 10, 20, 0xB0, 10, 20},
        {0xB0, 1, 64, 127, 0xB0, 64, 127}, {0xB0, 1, 91, 40, 0xB0, 91, 40},
        {0xB0, 1, 93, 10, 0xB0, 93, 10},   {0xB0, 1, 1, 30, 0xB0, 1, 30},
    };
    for (const Case& c : cases) {
        const std::optional<MidiMessage> m =
            SoundFontSynth::to_midi(HmiEvent{0, c.kind, c.ch, c.d1, c.d2});
        CHECK(m == (MidiMessage{c.ch, c.command, c.m1, c.m2}));
    }

    // 12000 = 93 * 128 + 96: LSB 96, MSB 93.
    CHECK(SoundFontSynth::to_midi(HmiEvent{0, 0xE0, 4, 12000, 0}) ==
          (MidiMessage{4, 0xE0, 96, 93}));

    // HMI's own controllers, bank select and tempo metas are dropped.
    for (const auto& [kind, d1] : {std::pair{0xB0, 103}, std::pair{0xB0, 105},
                                   std::pair{0xB0, 110}, std::pair{0xB0, 0},
                                   std::pair{0x51, 500000}}) {
        CHECK(!SoundFontSynth::to_midi(HmiEvent{0, kind, 0, d1, 0}));
    }
}

std::vector<float> render(double seconds) {
    SoundFontSynth synth(SoundFontSynth::parse(tiny_sound_font::build()), rate);
    synth.set_loop(false);
    synth.play({HmiEvent{0, 0xC0, 0, 0, 0}, HmiEvent{0, 0x90, 0, 69, 110},
                HmiEvent{60, 0x80, 0, 69, 0}},
               120, 120);
    std::vector<float> buffer(static_cast<std::size_t>(seconds * rate) * 2);
    synth.render(buffer.data(), buffer.size());
    return buffer;
}

double rms(const std::vector<float>& s, std::size_t from, std::size_t count) {
    double sum = 0.0;
    for (std::size_t i = from; i < from + count && i < s.size(); ++i) {
        sum += static_cast<double>(s[i]) * s[i];
    }
    return std::sqrt(sum / static_cast<double>(count == 0 ? 1 : count));
}

void note_sounds_then_fades() {
    const std::vector<float> buffer = render(2.0);
    bool finite = true;
    for (float v : buffer) {
        finite = finite && std::isfinite(v);
    }
    CHECK(finite);

    // Sounding while the note is held (0-0.5 s), silent long after its
    // note-off.
    const double held = rms(buffer, rate / 10 * 2, rate / 5 * 2);
    const double late = rms(buffer, rate * 3 / 2 * 2, rate / 5 * 2);
    CHECK(held > 0.01);
    CHECK(late < held / 100.0);
}

void same_events_give_same_samples() { CHECK(render(0.5) == render(0.5)); }

void ids_are_checked() {
    for (const char* id : {"b.sf2", "Roland.SC-55.SF2"}) {
        CHECK(SoundFonts::is_id(id));
    }
    for (const char* id : {"x/../a.sf2", "../a.sf2", "..sf2", "a/b.sf2",
                           "a\\b.sf2", "/a.sf2", "C:a.sf2", ".sf2", "a.txt",
                           ""}) {
        CHECK(!SoundFonts::is_id(id));
    }
    // A control character.
    CHECK(!SoundFonts::is_id("a\x07.sf2"));
}

void old_mod_ids_migrate() {
    CHECK(SoundFonts::from_setting("GeneralUser-GS.sf2") == "GeneralUser-GS.sf2");
    CHECK(SoundFonts::from_setting("skynet-soundfont/Roland.SC-55.sf2") ==
          "Roland.SC-55.sf2");
    for (const char* stored :
         {"x/../a.sf2", "a/b/c.sf2", "/a.sf2", "a/b.txt", ""}) {
        CHECK(SoundFonts::from_setting(stored).empty());
    }
}

void malformed_id_reads_null() {
    TempDir dir;
    dir.make("x");
    write(dir / "a.sf2", tiny_sound_font::build());
    write(dir / "x" / "a.sf2", tiny_sound_font::build());
    CHECK(!SoundFonts::read(dir.str(), "x/a.sf2"));
    CHECK(!SoundFonts::read(dir.str(), "x/../a.sf2"));
    CHECK(!SoundFonts::read(dir.str(), (dir / "a.sf2").u8string()));
    CHECK(SoundFonts::read(dir.str(), "a.sf2").has_value());
}

void oversize_file_is_rejected() {
    const Bytes bytes = tiny_sound_font::build();
    TempDir dir;
    dir.make();
    write(dir / "a.sf2", bytes);

    // A cap under the file's size reads null; at its size it reads.
    const auto size = static_cast<std::int64_t>(bytes.size());
    CHECK(!SoundFonts::read(dir.str(), "a.sf2", size - 1));
    CHECK(SoundFonts::read(dir.str(), "a.sf2", size) == bytes);
    CHECK(SoundFonts::max_bytes() >= (std::int64_t{128} << 20));
}

void corrupt_sf2_does_not_parse() {
    bool threw = false;
    try {
        SoundFontSynth::parse(corrupt());
    } catch (const std::exception&) {
        threw = true;
    }
    CHECK(threw);
}

void scan_sees_a_file_added_later() {
    TempDir dir;
    dir.make();
    write(dir / "a.sf2", tiny_sound_font::build());
    CHECK(SoundFonts::scan(dir.str()) == std::vector<std::string>{"a.sf2"});

    write(dir / "b.sf2", tiny_sound_font::build());
    CHECK(SoundFonts::scan(dir.str()) ==
          (std::vector<std::string>{"a.sf2", "b.sf2"}));
}

void no_folder_no_sound_fonts() {
    TempDir dir;
    CHECK(SoundFonts::scan(dir.str()).empty());
    dir.make();
    CHECK(SoundFonts::scan(dir.str()).empty());
}

void finds_files_directly_in_the_folder() {
    const Bytes bytes = tiny_sound_font::build();
    TempDir dir;
    dir.make("deeper");
    write(dir / "Tiny.sf2", bytes);
    write(dir / "Roland.SC-55.sf2", bytes);
    write(dir / "deeper" / "Nested.sf2", bytes);
    write(dir / "readme.txt", Bytes{'n', 'o'});

    const std::vector<std::string> found = SoundFonts::scan(dir.str());
    CHECK(found == (std::vector<std::string>{"Roland.SC-55.sf2", "Tiny.sf2"}));
    if (found.empty()) {
        return;
    }
    CHECK(SoundFonts::read(dir.str(), found[0]) == bytes);
    CHECK(SoundFonts::label(found[0]) == "ROLAND.SC-55");
    CHECK(!SoundFonts::read(dir.str(), "Missing.sf2"));
}

/// A song: one note held a while, as audio_tests' minimal_song (program 5 on
/// channel 1, note 60).
Bytes song() {
    const Bytes stream{0x00, 0x91, 60, 100, 0x81, 0x00, 0x0A, 0xC1, 5,
                       0x00, 0x91, 61, 0,   0,    0x00, 0xFF, 0x2F, 0};
    const std::string_view magic = skynet::formats::HmiFile::magic;
    Bytes b(magic.begin(), magic.end());
    auto pad_to = [&b](std::size_t size) { b.resize(std::max(b.size(), size)); };
    auto u16 = [&b](int v) {
        b.push_back(static_cast<std::uint8_t>(v & 0xFF));
        b.push_back(static_cast<std::uint8_t>((v >> 8) & 0xFF));
    };
    auto u32 = [&b](std::uint32_t v) {
        for (int i = 0; i < 4; ++i) {
            b.push_back(static_cast<std::uint8_t>((v >> (8 * i)) & 0xFF));
        }
    };
    pad_to(0xD2);
    u16(480);
    u16(120);
    pad_to(0xE4);
    u16(1);
    u16(0);
    u32(0xF0);
    pad_to(0xF0);
    u32(0x100);
    pad_to(0x100);
    const std::string_view track = skynet::formats::HmiFile::track_magic;
    b.insert(b.end(), track.begin(), track.end());
    pad_to(0x157);
    u32(0x60);
    pad_to(0x160);
    b.insert(b.end(), stream.begin(), stream.end());
    return b;
}

enum class BadFont { Throws, Corrupt, Missing };

/// A .sf2 that throws, does not parse or is not there: the music thread lives
/// on and the port's synth plays.
void bad_sound_font_falls_back(BadFont kind) {
    MusicPlayer::ReadFontFn read;
    switch (kind) {
        case BadFont::Throws:
            read = []() -> std::optional<Bytes> {
                throw std::invalid_argument("bad path");
            };
            break;
        case BadFont::Corrupt:
            read = [] { return std::optional<Bytes>(corrupt()); };
            break;
        case BadFont::Missing:
            read = [] { return std::optional<Bytes>(); };
            break;
    }

    retroeng::audio::Mixer mixer(rate);
    const Bytes bytes = song();
    MusicPlayer music(mixer, [&bytes](std::string_view) {
        return std::optional<Bytes>(bytes);
    });
    music.use_sound_font(std::string("a.sf2"), read);
    music.play_title();

    // Pull until sound reaches the mixer (the producer starts the song
    // first).
    std::vector<float> block(
        static_cast<std::size_t>(retroeng::audio::Mixer::block_frames) * 2);
    const auto deadline =
        std::chrono::steady_clock::now() + std::chrono::seconds(10);
    double sum = 0.0;
    while (sum == 0.0 && std::chrono::steady_clock::now() < deadline) {
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
        mixer.mix(block.data(), block.size());
        for (float v : block) {
            sum += static_cast<double>(v) * v;
        }
    }
    CHECK(sum > 0.0);
}

/// A good .sf2 plays through the SoundFont synth.
void good_sound_font_plays() {
    retroeng::audio::Mixer mixer(rate);
    const Bytes bytes = song();
    MusicPlayer music(mixer, [&bytes](std::string_view) {
        return std::optional<Bytes>(bytes);
    });
    music.use_sound_font(std::string("tiny.sf2"), [] {
        return std::optional<Bytes>(tiny_sound_font::build());
    });
    music.play_title();

    std::vector<float> block(
        static_cast<std::size_t>(retroeng::audio::Mixer::block_frames) * 2);
    const auto deadline =
        std::chrono::steady_clock::now() + std::chrono::seconds(10);
    double sum = 0.0;
    while (sum == 0.0 && std::chrono::steady_clock::now() < deadline) {
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
        mixer.mix(block.data(), block.size());
        for (float v : block) {
            sum += static_cast<double>(v) * v;
        }
    }
    CHECK(sum > 0.0);
}

/// Mixes until sound reaches the mixer or 10 s pass; whether it did.
bool sounds(retroeng::audio::Mixer& mixer) {
    std::vector<float> block(
        static_cast<std::size_t>(retroeng::audio::Mixer::block_frames) * 2);
    const auto deadline =
        std::chrono::steady_clock::now() + std::chrono::seconds(10);
    while (std::chrono::steady_clock::now() < deadline) {
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
        mixer.mix(block.data(), block.size());
        for (float v : block) {
            if (v != 0.0f) {
                return true;
            }
        }
    }
    return false;
}

/// Waits up to 5 s for `reads` to reach `count`; then holds 300 ms more so
/// a read too many shows.
int reads_after(const std::atomic<int>& reads, int count) {
    const auto deadline =
        std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (reads.load() < count && std::chrono::steady_clock::now() < deadline) {
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
    return reads.load();
}

/// A font that fails while it plays (no SoundFont synth at 8 kHz, below
/// MeltySynth's 16): the port's synth takes over. A settings change asks
/// for the same font again and is skipped while the file stays as it was;
/// a changed file, or the user picking the font, reads it again.
void failed_font_is_skipped_until_it_changes() {
    using skynet::audio::FontAsk;
    using skynet::audio::FontStamp;
    constexpr int low_rate = 8000;
    retroeng::audio::Mixer mixer(low_rate);
    const Bytes bytes = song();
    MusicPlayer music(mixer, [&bytes](std::string_view) {
        return std::optional<Bytes>(bytes);
    });
    std::atomic<int> reads{0};
    const auto read = [&reads] {
        ++reads;
        return std::optional<Bytes>(tiny_sound_font::build());
    };
    const FontStamp file{100, 1};
    const FontStamp changed{100, 2};

    music.use_sound_font(std::string("a.sf2"), read, file, FontAsk::Pick);
    music.play_title();
    CHECK(sounds(mixer));
    CHECK_EQ(1, reads_after(reads, 1));

    music.use_sound_font(std::string("a.sf2"), read, file, FontAsk::Setting);
    CHECK_EQ(1, reads_after(reads, 2));

    music.use_sound_font(std::string("a.sf2"), read, changed, FontAsk::Setting);
    CHECK_EQ(2, reads_after(reads, 2));

    music.use_sound_font(std::string("a.sf2"), read, changed, FontAsk::Pick);
    CHECK_EQ(3, reads_after(reads, 3));
}

}  // namespace

TEST_SUITE("sound_font") {

TEST_CASE("sound_font: events map to midi") {
    events_map_to_midi();
}

TEST_CASE("sound_font: note sounds then fades") {
    note_sounds_then_fades();
}

TEST_CASE("sound_font: same events give same samples") {
    same_events_give_same_samples();
}

TEST_CASE("sound_font: ids are checked") {
    ids_are_checked();
}

TEST_CASE("sound_font: old mod ids migrate") {
    old_mod_ids_migrate();
}

TEST_CASE("sound_font: malformed id reads null") {
    malformed_id_reads_null();
}

TEST_CASE("sound_font: oversize file is rejected") {
    oversize_file_is_rejected();
}

TEST_CASE("sound_font: corrupt sf2 does not parse") {
    corrupt_sf2_does_not_parse();
}

TEST_CASE("sound_font: scan sees a file added later") {
    scan_sees_a_file_added_later();
}

TEST_CASE("sound_font: no folder no sound fonts") {
    no_folder_no_sound_fonts();
}

TEST_CASE("sound_font: finds files directly in the folder") {
    finds_files_directly_in_the_folder();
}

TEST_CASE("sound_font: more") {
    bad_sound_font_falls_back(BadFont::Throws);
    bad_sound_font_falls_back(BadFont::Corrupt);
    bad_sound_font_falls_back(BadFont::Missing);
    good_sound_font_plays();
    failed_font_is_skipped_until_it_changes();
}

}  // TEST_SUITE

}  // namespace skynet_tests
