#include "support/test_support.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include "support/bytes_builder.h"
#include "retroeng/audio/mixer.h"
#include "retroeng/core/virtual_file_system.h"
#include "formats/hmi_file.h"
#include "audio/instruments.h"
#include "audio/midi_synth.h"
#include "audio/music_player.h"
#include "audio/music_tracks.h"
#include "audio/player_sounds.h"
#include "audio/sound_bank.h"
#include "audio/sound_ids.h"
#include "audio/sound_mods.h"

namespace skynet_tests {

namespace {

using skynet::formats::HmiEvent;
using skynet::formats::HmiFile;
using skynet::audio::DrumKind;
using skynet::audio::Instruments;
using skynet::audio::MidiSynth;
using skynet::audio::MusicPlayer;
using skynet::audio::MusicTracks;
using skynet::audio::PlayerSounds;
using skynet::audio::SoundBank;
using retroeng::audio::Looping;

constexpr int rate = 44100;

/// Two seconds at 120 ticks/s: a piano note over a pad chord, drums, a volume
/// change, a bend and a program change.
std::vector<HmiEvent> song() {
    return {
        {0, 0xC0, 1, 88, 0},     {0, 0xB0, 0, 7, 110},
        {0, 0x90, 0, 60, 100},   {0, 0x90, 1, 48, 80},
        {0, 0x90, 1, 55, 80},    {0, 0x90, 9, 36, 120},
        {30, 0x90, 9, 42, 90},   {60, 0x80, 0, 60, 0},
        {60, 0x90, 9, 38, 110},  {60, 0xE0, 1, 12000, 0},
        {90, 0x90, 9, 42, 90},   {120, 0xC0, 0, 40, 0},
        {120, 0x90, 0, 64, 90},  {180, 0x80, 1, 48, 0},
        {180, 0x80, 1, 55, 0},   {200, 0x80, 0, 64, 0},
    };
}

std::vector<float> render(double seconds, bool loop = false) {
    MidiSynth synth(rate);
    synth.set_loop(loop);
    synth.play(song(), 240, 120);
    std::vector<float> buffer(static_cast<std::size_t>(seconds * rate) * 2);
    synth.render(buffer.data(), buffer.size());
    return buffer;
}

double rms(const std::vector<float>& samples, std::size_t from,
           std::size_t count) {
    double sum = 0.0;
    const std::size_t end = std::min(samples.size(), from + count);
    for (std::size_t i = from; i < end; i++) {
        sum += static_cast<double>(samples[i]) * samples[i];
    }

    return std::sqrt(sum / static_cast<double>(std::max<std::size_t>(1, end - from)));
}

bool named(int id, std::string_view name) {
    const std::optional<std::string_view> found =
        skynet::audio::SoundIds::name_of(id);
    return found.has_value() && *found == name;
}

/// A song with one track: a note, a program change and an end (the shape
/// hmi_file_tests parses).
std::vector<std::uint8_t> minimal_song() {
    const std::vector<std::uint8_t> stream{
        0x00, 0x91, 60, 100, 0x81, 0x00, 0x0A, 0xC1, 5,
        0x00, 0x91, 61, 0,   0,    0x00, 0xFF, 0x2F, 0};
    Bytes b;
    b.ascii(HmiFile::magic)
        .pad_to(0xD2)
        .u16(480)
        .u16(120)
        .pad_to(0xE4)
        .u16(1)
        .u16(0)
        .u32(0xF0)
        .pad_to(0xF0);
    b.u32(0x100);
    b.pad_to(0x100);
    b.ascii(HmiFile::track_magic)
        .pad_to(0x157)
        .u32(0x60)
        .pad_to(0x160)
        .raw(stream.data(), stream.size());
    return b.data();
}

bool all_finite(const std::vector<float>& samples) {
    return std::all_of(samples.begin(), samples.end(),
                       [](float v) { return std::isfinite(v); });
}

void synth_is_deterministic_and_chunk_independent() {
    CHECK(render(2) == render(2));

    const std::vector<float> whole = render(1);
    MidiSynth synth(rate);
    synth.set_loop(false);
    synth.play(song(), 240, 120);
    std::vector<float> pieces(whole.size());
    for (std::size_t at = 0; at < pieces.size(); at += 2 * 333) {
        synth.render(pieces.data() + at,
                     std::min<std::size_t>(2 * 333, pieces.size() - at));
    }

    CHECK(whole == pieces);
}

void synth_sounds_while_notes_play_and_fades_after() {
    const std::vector<float> samples = render(3);
    CHECK(all_finite(samples));
    const double loud = rms(samples, 0, static_cast<std::size_t>(rate) * 2);
    CHECK(loud > 0.02);
    CHECK(loud <= 1.0);

    // Everything is off at tick 200 (1.67 s); the slowest release is 0.7 s.
    const double tail = rms(samples, static_cast<std::size_t>(2.6 * rate) * 2,
                            samples.size());
    CHECK(tail < 1e-6);

    // Mono into both channels.
    for (std::size_t i = 0; i + 1 < samples.size(); i += 2) {
        CHECK_EQ(samples[i], samples[i + 1]);
    }
}

void synth_loops_from_the_start() {
    const std::vector<float> samples = render(5, true);
    // The second pass starts at 2 s with the piano and the kick.
    CHECK(rms(samples, static_cast<std::size_t>(2 * rate) * 2, rate / 2) >
          0.02);
    CHECK(rms(samples, static_cast<std::size_t>(4 * rate) * 2, rate / 2) >
          0.02);
}

void instruments_loop_a_whole_number_of_periods() {
    const auto tone = Instruments::build_tone(Instruments::family(48));
    const int loop_begin = tone.second;
    CHECK_EQ(Instruments::loop_length,
             static_cast<int>(tone.first.size()) - loop_begin);
    CHECK(std::fabs(Instruments::loop_hz() - 260.0) < 1e-9);
    CHECK(std::fabs(tone.first[static_cast<std::size_t>(loop_begin)] -
                    tone.first.back()) <= 0.2f);
}

void instrument_builds_are_deterministic_and_in_range() {
    for (int program = 0; program < 128; program += 8) {
        CHECK(Instruments::build_program(program).samples ==
              Instruments::build_program(program).samples);
    }

    for (int note : {35, 37, 38, 39, 41, 42, 46, 49, 51, 53, 54, 56, 60}) {
        const auto drum = Instruments::build_drum(note);
        CHECK(drum.samples == Instruments::build_drum(note).samples);
        CHECK(std::all_of(drum.samples.begin(), drum.samples.end(),
                          [](float v) { return v >= -1.0f && v <= 1.0f; }));
    }

    CHECK(Instruments::drum(35).id == 36);
    CHECK(Instruments::drum(38).kind == DrumKind::Snare);
}

void music_track_table_picks_the_song() {
    CHECK(MusicTracks::for_map_type(0) == "T200.HMI");
    CHECK(MusicTracks::for_map_type(1) == "T205.HMI");
    CHECK(MusicTracks::for_map_type(11) == "T305.HMI");
    CHECK(MusicTracks::for_map_type(12) == "T200.HMI");
    CHECK(MusicTracks::for_map_type(-1) == "T200.HMI");
    CHECK(MusicTracks::title == "TITLE.HMI");
}

void player_sounds_pick_surfaces_and_step() {
    CHECK_EQ(PlayerSounds::ground, PlayerSounds::surface_of(0));
    CHECK_EQ(PlayerSounds::metal, PlayerSounds::surface_of(1));
    CHECK_EQ(PlayerSounds::sewer, PlayerSounds::surface_of(2));
    CHECK_EQ(PlayerSounds::wood, PlayerSounds::surface_of(3));
    CHECK_EQ(PlayerSounds::wood, PlayerSounds::surface_of(11));
    CHECK_EQ(PlayerSounds::ground, PlayerSounds::surface_of(12));
    CHECK_EQ(PlayerSounds::ground, PlayerSounds::surface_of(-1));

    CHECK(named(PlayerSounds::landing()[PlayerSounds::ground], "jmpcon.raw"));
    CHECK(named(PlayerSounds::landing()[PlayerSounds::metal], "jmpmet.raw"));
    CHECK(named(PlayerSounds::left_foot()[PlayerSounds::metal], "lfwmet.raw"));
    CHECK(named(PlayerSounds::right_foot()[PlayerSounds::ground], "rfwgrv.raw"));

    PlayerSounds body;
    body.enter(1);
    CHECK_EQ(PlayerSounds::metal, body.surface());

    std::vector<skynet::audio::BodySound> heard;
    for (int i = 0; i < 4000; i++) {
        body.tick(0.01f, 100.0f, true, 0.0f, 0.0f, false, false, heard);
    }

    CHECK(heard.size() >= 2);
    bool left = false;
    bool right = false;
    for (const auto& sound : heard) {
        CHECK(sound.overlap == SoundBank::DosOverlap::Restart);
        left = left || sound.id == PlayerSounds::left_foot()[PlayerSounds::metal];
        right =
            right || sound.id == PlayerSounds::right_foot()[PlayerSounds::metal];
    }

    CHECK(left);
    CHECK(right);

    std::vector<skynet::audio::BodySound> landing;
    body.tick(0.01f, 0.0f, true, 0.0f, 150.0f, false, false, landing);
    CHECK(landing.size() == 1);
    CHECK(landing[0].id == PlayerSounds::landing()[PlayerSounds::metal]);
    CHECK(landing[0].overlap == SoundBank::DosOverlap::Skip);

    std::vector<skynet::audio::BodySound> wading;
    PlayerSounds wader;
    wader.enter(0);
    for (int i = 0; i < 4000; i++) {
        wader.tick(0.01f, 100.0f, true, 0.0f, 0.0f, true, false, wading);
    }

    CHECK(!wading.empty());
    for (const auto& sound : wading) {
        CHECK((sound.id == PlayerSounds::left_wade ||
               sound.id == PlayerSounds::right_wade));
    }

    std::vector<skynet::audio::BodySound> under;
    PlayerSounds diver;
    diver.enter(0);
    for (int i = 0; i < 4000; i++) {
        diver.tick(0.01f, 100.0f, true, 0.0f, 0.0f, false, true, under);
    }

    CHECK(under.empty());

    CHECK_EQ(18, PlayerSounds::pain_grunt(0));
    CHECK_EQ(105, PlayerSounds::pain_grunt(3));
    CHECK_EQ(101, PlayerSounds::pain_grunt(4));
    CHECK_EQ(105, PlayerSounds::pain_grunt(15));
}

/// A sound still playing outlives a mods change: the bank's cache lets its
/// samples go when the mods change, while the voice still mixes them.
void sound_bank_keeps_a_playing_sound() {
    retroeng::audio::Mixer mixer(rate);
    std::shared_ptr<retroeng::VirtualFileSystem> mods =
        std::make_shared<retroeng::VirtualFileSystem>();
    skynet::audio::SoundMods sound_mods(
        [&mods] { return mods; },
        [] { return std::shared_ptr<retroeng::VirtualFileSystem>(); });
    // One second of 8-bit samples for every name.
    SoundBank bank(
        mixer,
        [](std::string_view) {
            return std::optional<std::vector<std::uint8_t>>(
                std::vector<std::uint8_t>(rate, 0xC0));
        },
        &sound_mods);

    const retroeng::audio::VoiceHandle first = bank.play_2d("FIRST.RAW");
    CHECK(!first.is_none());
    std::vector<float> block(
        static_cast<std::size_t>(retroeng::audio::Mixer::block_frames) * 2);
    mixer.mix(block.data(), block.size());

    // A mod mounted: the next sound reads through the new files.
    mods = std::make_shared<retroeng::VirtualFileSystem>();
    bank.play_2d("SECOND.RAW");
    mixer.mix(block.data(), block.size());
    CHECK(mixer.is_playing(first));
}

/// The bank outlives none of its sounds' voices: its destructor stops voices
/// asynchronously, so the audio thread may still mix a cached sample after its
/// owner is gone.
void sound_owners_outlive_their_voices() {
    retroeng::audio::Mixer mixer(rate);

    std::atomic<bool> mixing{true};
    std::thread audio([&mixer, &mixing] {
        std::vector<float> block(
            static_cast<std::size_t>(retroeng::audio::Mixer::block_frames) *
            2);
        while (mixing.load()) {
            mixer.mix(block.data(), block.size());
        }
    });

    // Each owner plays, the audio thread mixes, then the owner goes.
    for (int i = 0; i < 200; ++i) {
        auto bank = std::make_unique<SoundBank>(mixer, [](std::string_view) {
            return std::optional<std::vector<std::uint8_t>>(
                std::vector<std::uint8_t>(rate, 0xC0));
        });
        bank->play_2d("ONCE.RAW");
        std::this_thread::sleep_for(std::chrono::microseconds(300));
        bank.reset();
    }

    mixing.store(false);
    audio.join();
}

void music_player_handles_a_missing_song() {
    retroeng::audio::Mixer mixer(rate);
    MusicPlayer player(mixer, [](std::string_view) {
        return std::optional<std::vector<std::uint8_t>>{};
    });
    CHECK(player.song("MISSING.HMI") == nullptr);

    const auto deadline =
        std::chrono::steady_clock::now() + std::chrono::seconds(2);
    player.play("MISSING.HMI");
    while (player.current().has_value() &&
           std::chrono::steady_clock::now() < deadline) {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }

    CHECK(!player.current().has_value());
    CHECK_EQ(0, player.underruns());
}

void music_player_feeds_the_music_bus() {
    retroeng::audio::Mixer mixer(rate);
    const std::vector<std::uint8_t> bytes = minimal_song();
    CHECK(HmiFile::parse(bytes).has_value());
    MusicPlayer player(
        mixer, [&bytes](std::string_view) {
            return std::optional<std::vector<std::uint8_t>>(bytes);
        });

    // The menu song is not the map's, but the file name is only a key.
    player.play("TITLE.HMI");
    CHECK(player.current().has_value());
    CHECK_EQ(std::string("TITLE.HMI"), *player.current());
    CHECK(player.song("title.hmi") != nullptr);

    std::vector<float> block(
        static_cast<std::size_t>(retroeng::audio::Mixer::block_frames) * 2);
    double sum = 0.0;
    const auto deadline =
        std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (sum == 0.0 && std::chrono::steady_clock::now() < deadline) {
        mixer.mix(block.data(), block.size());
        for (float value : block) {
            sum += static_cast<double>(value) * value;
        }

        if (sum == 0.0) {
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
    }

    CHECK(sum > 0.0);
    player.stop();
    CHECK(!player.current().has_value());
    CHECK_EQ(0, player.underruns());
}

}  // namespace

// ---- ENHANCED robot sounds (SoundBankTests, C# cea8727) --------------------

using Vec3 = retroeng::Vec3;

/// A bank whose every sample is a second at full level, its listener at the
/// origin facing -Z; `walls` answers every muffling ray.
std::unique_ptr<SoundBank> loud_bank(retroeng::audio::Mixer& mixer,
                                     SoundBank::Rules rules, bool walls) {
    auto bank = std::make_unique<SoundBank>(mixer, [](std::string_view) {
        return std::optional<std::vector<std::uint8_t>>(
            std::vector<std::uint8_t>(rate, 255));
    });
    bank->rules = rules;
    bank->occluded = [walls](const Vec3&, const Vec3&) { return walls; };
    bank->set_listener(Vec3{}, Vec3{0.0f, 0.0f, -1.0f}, Vec3{0.0f, 1.0f, 0.0f});
    return bank;
}

float heard(retroeng::audio::Mixer& mixer, retroeng::audio::VoiceHandle voice) {
    std::vector<float> block(
        static_cast<std::size_t>(retroeng::audio::Mixer::block_frames) * 2);
    mixer.mix(block.data(), block.size());
    return mixer.loudness(voice);
}

void robot_sound_muffled(SoundBank::Rules rules, bool walls, float above,
                         float gain) {
    using skynet::audio::SoundIds;
    retroeng::audio::Mixer mixer(rate);
    const auto bank = loud_bank(mixer, rules, walls);
    const Vec3 at = above > 0.0f ? Vec3{0.0f, above, 0.0f}
                                 : Vec3{0.0f, 0.0f, -100.0f};
    const retroeng::audio::VoiceHandle voice =
        bank->play_dos_3d(SoundIds::explosion1, at, SoundBank::Placed::Robot);
    const float expected = gain * SoundBank::dos_fade(at.length());
    CHECK(std::fabs(expected - heard(mixer, voice)) < 0.005f);
}

void robot_moves_reach_less() {
    using skynet::audio::SoundIds;
    using Placed = SoundBank::Placed;
    const Vec3 far{0.0f, 0.0f, -(SoundBank::move_reach + 100.0f)};
    retroeng::audio::Mixer mixer(rate);
    const auto enhanced = loud_bank(mixer, SoundBank::Rules::Enhanced, false);
    CHECK(enhanced->play_dos_3d(SoundIds::explosion1, far, Placed::RobotMove)
              .is_none());
    CHECK(!enhanced->play_dos_3d(SoundIds::explosion1, far, Placed::Robot)
               .is_none());
    const auto dos = loud_bank(mixer, SoundBank::Rules::Dos, false);
    CHECK(!dos->play_dos_3d(SoundIds::explosion1, far, Placed::RobotMove)
               .is_none());
}

void robot_moves_share_voices() {
    using skynet::audio::SoundIds;
    using Placed = SoundBank::Placed;
    retroeng::audio::Mixer mixer(rate);
    const auto bank = loud_bank(mixer, SoundBank::Rules::Enhanced, false);
    std::vector<retroeng::audio::VoiceHandle> voices;
    for (int i = 0; i < SoundBank::move_voices; ++i) {
        const Vec3 at{0.0f, 0.0f, -200.0f - 100.0f * static_cast<float>(i)};
        voices.push_back(
            bank->play_dos_3d(SoundIds::explosion1, at, Placed::RobotMove));
    }
    for (const retroeng::audio::VoiceHandle& v : voices) {
        CHECK(!v.is_none());
    }

    // Full: a farther one gets none, a nearer one takes the farthest's;
    // other sounds still play.
    CHECK(bank->play_dos_3d(SoundIds::explosion1, Vec3{0.0f, 0.0f, -600.0f},
                            Placed::RobotMove)
              .is_none());
    CHECK(!bank->play_dos_3d(SoundIds::explosion1, Vec3{0.0f, 0.0f, -150.0f},
                             Placed::RobotMove)
               .is_none());
    std::vector<float> block(
        static_cast<std::size_t>(retroeng::audio::Mixer::block_frames) * 2);
    mixer.mix(block.data(), block.size());
    CHECK(!mixer.is_playing(voices.back()));
    CHECK(!bank->play_dos_3d(SoundIds::explosion1, Vec3{0.0f, 0.0f, -600.0f})
               .is_none());
}

TEST_SUITE("audio") {

TEST_CASE("audio: all") {
    using Rules = SoundBank::Rules;
    robot_sound_muffled(Rules::Enhanced, true, 0.0f, 0.5f);    // wall
    robot_sound_muffled(Rules::Enhanced, true, 200.0f, 0.18f); // wall, floor
    robot_sound_muffled(Rules::Enhanced, false, 200.0f, 0.7f); // other floor
    robot_sound_muffled(Rules::Enhanced, false, 0.0f, 1.0f);
    robot_sound_muffled(Rules::Dos, true, 200.0f, 1.0f);  // never muffled
    robot_moves_reach_less();
    robot_moves_share_voices();
    synth_is_deterministic_and_chunk_independent();
    synth_sounds_while_notes_play_and_fades_after();
    synth_loops_from_the_start();
    instruments_loop_a_whole_number_of_periods();
    instrument_builds_are_deterministic_and_in_range();
    music_track_table_picks_the_song();
    player_sounds_pick_surfaces_and_step();
    sound_bank_keeps_a_playing_sound();
    sound_owners_outlive_their_voices();
    music_player_handles_a_missing_song();
    music_player_feeds_the_music_bus();
}

}  // TEST_SUITE

}  // namespace skynet_tests
