// Port of SkyNet.Formats.Tests/VidFileTests.cs and SkyNet.Game.Tests/Audio/
// MovieCuesTests.cs (package G8a): the .VID reader on hand-made movies and,
// with SKYNET_TEST_DATA, on the game's own; Future Shock's cue tracks.

#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <memory>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

#include "support/bytes_builder.h"
#include "formats/bsa.h"
#include "formats/game_data.h"
#include "formats/md5.h"
#include "formats/vid_file.h"
#include "audio/movie_cues.h"
#include "audio/sound_bank.h"
#include "support/test_support.h"

namespace skynet_tests {

namespace {

using skynet::formats::VidFile;

std::unique_ptr<VidFile> open_bytes(const std::vector<std::uint8_t>& bytes) {
    return VidFile::open(std::make_unique<std::istringstream>(
        std::string(bytes.begin(), bytes.end())));
}

// A 4 x 2 movie: palette, sound, a whole frame, a sound block, a change from
// row 1, the end.
std::vector<std::uint8_t> movie() {
    Bytes b;
    b.ascii(std::string_view("VID\0", 4)).u8(2).u16(2).u16(4).u16(2).u16(4).u16(14);
    b.u8(0x02);
    for (int i = 0; i < 768; ++i) {
        b.u8(i % 64);
    }
    b.u8(0x7C).u16(0).u8(166).u16(740).zeros(740);
    b.u8(0x03).u16(0).u8(0x83).u8(7).u8(2).u8(1).u8(2).u8(0x82).u8(9);
    b.u8(0x00);
    b.u8(0x7D).u16(925).zeros(925);
    b.u8(0x04).u16(1).u16(1).u8(0x81).u8(1).u8(5).u8(0);
    b.u8(0x14);
    return b.data();
}

bool near(double expected, double actual, double tolerance) {
    return std::fabs(expected - actual) <= tolerance;
}

std::optional<std::string> data_dir() {
    if (const char* value = std::getenv("SKYNET_TEST_DATA")) {
        return std::string(value);
    }
    return std::nullopt;
}

void test_decodes_runs_skips_and_rows() {
    const auto vid = open_bytes(movie());
    CHECK(vid != nullptr);
    if (!vid) {
        return;
    }
    CHECK_EQ(4, vid->width());
    CHECK_EQ(2, vid->height());
    CHECK_EQ(2, vid->frame_count());

    CHECK(vid->next());
    CHECK((vid->pixels() == std::vector<std::uint8_t>{7, 7, 7, 1, 2, 9, 9, 0}));

    CHECK(vid->next());
    CHECK((vid->pixels() == std::vector<std::uint8_t>{7, 7, 7, 1, 2, 5, 9, 0}));
    CHECK(!vid->next());
}

void test_frames_and_sound_share_one_clock() {
    const auto vid = open_bytes(movie());
    CHECK(vid != nullptr);
    if (!vid) {
        return;
    }
    CHECK_EQ(VidFile::sample_rate, vid->audio_rate());
    CHECK_EQ(static_cast<std::size_t>(740 + 925), vid->audio().size());
    CHECK(near(740.0 / VidFile::sample_rate, vid->frame_time(1), 1e-9));
    CHECK(near(static_cast<double>(vid->audio().size()) / vid->audio_rate(),
               vid->seconds(), 1e-9));
}

void test_not_a_vid_is_null() {
    const std::string voc = "VOC";
    std::vector<std::uint8_t> bytes(voc.begin(), voc.end());
    bytes.push_back(0);
    bytes.insert(bytes.end(), 18, 'x');
    CHECK(open_bytes(bytes) == nullptr);

    std::vector<std::uint8_t> cut = movie();
    cut.resize(900);
    CHECK(open_bytes(cut) == nullptr);
}

// DOS's player (0x143ac8) copies a block 0 as a whole frame without RLE; the
// Russian Future Shock's BEGIN is made of them (#109).
void test_raw_frames() {
    Bytes b;
    b.ascii(std::string_view("VID\0", 4)).u8(2).u16(2).u16(4).u16(2).u16(4).u16(14);
    b.u8(0x02).zeros(768);
    b.u8(0x00).u16(0).u8(1).u8(2).u8(3).u8(4).u8(0x14).u8(0).u8(0x7D).u8(8);
    b.u8(0x00).u16(1).u8(0).u8(9).u8(9).u8(9).u8(9).u8(9).u8(9).u8(9);
    b.u8(0x14);
    const auto vid = open_bytes(b.data());
    REQUIRE(vid != nullptr);
    CHECK_EQ(2, vid->frame_count());
    CHECK(vid->next());
    CHECK((vid->pixels() ==
           std::vector<std::uint8_t>{1, 2, 3, 4, 0x14, 0, 0x7D, 8}));
    CHECK(vid->next());
    CHECK((vid->pixels() == std::vector<std::uint8_t>{0, 9, 9, 9, 9, 9, 9, 9}));
}

// DOS's player stops at the header's last frame, whatever follows, and at an
// end block before it.
void test_frame_count_ends_it() {
    std::vector<std::uint8_t> tail = movie();
    tail.back() = 0x55;
    const auto longer = open_bytes(tail);
    REQUIRE(longer != nullptr);
    CHECK_EQ(2, longer->frame_count());

    std::vector<std::uint8_t> more = movie();
    more[5] = 9;
    const auto shorter = open_bytes(more);
    REQUIRE(shorter != nullptr);
    CHECK_EQ(2, shorter->frame_count());
}

// A header of 65535 x 65535 (4 GB a frame) is refused, not allocated.
void test_huge_size_is_null() {
    std::vector<std::uint8_t> bytes = movie();
    bytes[7] = bytes[8] = bytes[9] = bytes[10] = 0xFF;
    CHECK(open_bytes(bytes) == nullptr);
}

void test_row_past_the_frame_is_null() {
    // One 4 x 2 frame of changes from row 3 (row 2, the end, is an empty
    // change: LOGO has them).
    Bytes b;
    b.ascii(std::string_view("VID\0", 4)).u8(2).u16(1).u16(4).u16(2).u16(4).u16(14);
    b.u8(0x02).zeros(768);
    b.u8(0x04).u16(0).u16(3);
    b.u8(0x14);
    CHECK(open_bytes(b.data()) == nullptr);
}

// Time constant 255: 1 MHz, no sound card's rate.
void test_sound_rate_out_of_range_is_null() {
    std::vector<std::uint8_t> bytes = movie();
    bytes[16 + 768 + 3] = 255;
    CHECK(open_bytes(bytes) == nullptr);
}

// Name, frames, height, sound (Hz), a frame and the MD5 of its indices (an
// independent decoder's).
void test_real_movies_decode(const std::string& dir) {
    struct Real {
        const char* name;
        int frames;
        int height;
        int rate;
        int frame;
        const char* md5;
    };
    const Real real[] = {
        {"LOGO.VID", 64, 200, 11111, 40, "626f06901876f14fdd0440e4ee0b0209"},
        {"OPENING.VID", 843, 200, 11111, 400,
         "4c3142f82818d4dcbd219a963f9396fc"},
        {"SEQ10.VID", 2111, 186, 11111, 1000,
         "fbd85997e11a299949d8f468c81053c1"},
        {"BEGIN.VID", 553, 200, 0, 300, "9f26adc2887e0f54910fdee0aa130426"},
    };

    for (const Real& r : real) {
        const auto path =
            skynet::formats::GameDataLocator::find_file(dir, r.name);
        CHECK(path.has_value());
        if (!path) {
            continue;
        }
        const auto vid = VidFile::open_file(*path);
        CHECK(vid != nullptr);
        if (!vid) {
            continue;
        }
        CHECK_EQ(320, vid->width());
        CHECK_EQ(r.height, vid->height());
        CHECK_EQ(r.frames, vid->frame_count());
        CHECK_EQ(r.rate, vid->audio_rate());

        const auto first = vid->palette();
        while (vid->frame() < r.frame) {
            CHECK(vid->next());
        }
        CHECK_EQ(std::string(r.md5),
                 skynet::formats::md5_hex(
                     skynet::formats::ByteSpan{vid->pixels()}));
        if (std::string(r.name) == "OPENING.VID") {
            CHECK(first != vid->palette());
        }
        if (r.rate > 0) {
            const double diff =
                static_cast<double>(vid->audio().size()) / r.rate -
                vid->seconds();
            CHECK((diff >= -1.0 && diff <= 0.1));
        }
    }
}

void test_every_movie_opens(const std::string& dir) {
    int names = 0;
    int exact = 0;
    std::error_code error;
    for (const auto& entry :
         std::filesystem::directory_iterator(dir, error)) {
        std::string ext = entry.path().extension().string();
        for (char& c : ext) {
            c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        }
        if (ext != ".VID") {
            continue;
        }
        ++names;
        const auto vid = VidFile::open_file(entry.path().string());
        CHECK(vid != nullptr);
        if (!vid || vid->audio_rate() == 0) {
            continue;
        }

        // The sound never outlasts the pictures; most end together, a few
        // end silent (SCENE3's last 69 frames, 4.6 s; SEQ10's last 11).
        const double diff =
            static_cast<double>(vid->audio().size()) / vid->audio_rate() -
            vid->seconds();
        CHECK((diff >= -5.0 && diff <= 0.001));
        exact += diff > -0.001 ? 1 : 0;
    }
    CHECK(names >= 19);
    CHECK(exact >= 10);
}

// Future Shock's BEGIN and END carry no sound blocks; DOS (0x143fba) plays
// their RAW cues from the table at 0x3559e as the frames come.
void test_movie_cues(const std::string& dir) {
    using skynet::audio::MovieCues;
    using skynet::audio::SoundBank;
    const auto shock = skynet::formats::GameDataLocator::other_game_dir(dir);
    if (!shock) {
        return;
    }
    const auto data = skynet::formats::GameData::open(*shock, dir);
    CHECK(data != nullptr);
    if (!data) {
        return;
    }
    const auto archive = data->open_archive(SoundBank::archive);
    CHECK(archive != nullptr);
    if (!archive) {
        return;
    }
    const auto clip = [&archive](const std::string& name)
        -> std::shared_ptr<const retroeng::audio::Sound> {
        const auto bytes = archive->read(name);
        return bytes ? SoundBank::decode(name, *bytes) : nullptr;
    };

    for (const char* name : {"BEGIN", "END"}) {
        const auto vid =
            VidFile::open_file(data->path_of(std::string(name) + ".VID"));
        CHECK(vid != nullptr);
        if (!vid) {
            continue;
        }
        CHECK_EQ(0, vid->audio_rate());
        const auto track = MovieCues::soundtrack(name, *vid, clip);
        CHECK(track.has_value());
        if (!track) {
            continue;
        }
        CHECK(near(vid->seconds(),
                   track->frames() / static_cast<double>(track->sample_rate()),
                   0.05));
        bool loud = false;
        for (float v : track->samples()) {
            loud = loud || std::fabs(v) > 0.1f;
        }
        CHECK(loud);
    }

    // BEGIN's first cue (frame 1, BAMSTRET.RAW at full volume) starts with
    // the movie; the others are missing here.
    const auto vid = VidFile::open_file(data->path_of("BEGIN.VID"));
    const auto first = clip("BAMSTRET.RAW");
    CHECK((vid != nullptr && first != nullptr));
    if (vid && first) {
        const auto track = MovieCues::soundtrack(
            "begin", *vid,
            [&first](const std::string& name)
                -> std::shared_ptr<const retroeng::audio::Sound> {
                return name == "BAMSTRET.RAW" ? first : nullptr;
            });
        CHECK(track.has_value());
        if (track) {
            const auto n = static_cast<std::size_t>(first->frames());
            bool same = true;
            for (std::size_t i = 0; i < n; ++i) {
                same = same && track->samples()[i] == first->samples()[i];
            }
            CHECK(same);
            bool silent = true;
            for (std::size_t i = n; i < track->samples().size(); ++i) {
                silent = silent && track->samples()[i] == 0.0f;
            }
            CHECK(silent);
        }
    }

    // Other movies have no cues.
    const auto logo = VidFile::open_file(data->path_of("LOGO.VID"));
    if (logo) {
        CHECK(!MovieCues::soundtrack("LOGO", *logo, clip).has_value());
    }
}

}  // namespace

TEST_SUITE("vid_file") {

TEST_CASE("vid_file: test decodes runs skips and rows") {
    test_decodes_runs_skips_and_rows();
}

TEST_CASE("vid_file: test frames and sound share one clock") {
    test_frames_and_sound_share_one_clock();
}

TEST_CASE("vid_file: test not a vid is null") {
    test_not_a_vid_is_null();
}

TEST_CASE("vid_file: test raw frames") {
    test_raw_frames();
}

TEST_CASE("vid_file: test frame count ends it") {
    test_frame_count_ends_it();
}

TEST_CASE("vid_file: test huge size is null") {
    test_huge_size_is_null();
}

TEST_CASE("vid_file: test row past the frame is null") {
    test_row_past_the_frame_is_null();
}

TEST_CASE("vid_file: test sound rate out of range is null") {
    test_sound_rate_out_of_range_is_null();
}

TEST_CASE("vid_file: more") {
    if (const auto dir = data_dir()) {
        test_real_movies_decode(*dir);
        test_every_movie_opens(*dir);
        test_movie_cues(*dir);
    }
}

}  // TEST_SUITE

}  // namespace skynet_tests
