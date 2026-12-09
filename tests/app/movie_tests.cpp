// Port of SkyNet.Game.Tests/Menu/MovieTests.cs (package G8a): the movie
// clock, the movie screen and the campaign's movie moments in the menus.

#include <cmath>
#include <memory>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

#include "support/bytes_builder.h"
#include "retroeng/audio/mixer.h"
#include "formats/briefing.h"
#include "formats/vid_file.h"
#include "assets/missions/mission_table.h"
#include "ui/menu/menu_actions.h"
#include "ui/menu/menu_frame.h"
#include "ui/menu/menu_input.h"
#include "settings/menu_settings.h"
#include "ui/menu/menu_system.h"
#include "ui/menu/mission_screen.h"
#include "ui/menu/movie_screen.h"
#include "ui/menu/screens.h"
#include "support/test_support.h"

namespace skynet_tests {

namespace {

using skynet::formats::GameKind;
using skynet::formats::VidFile;
using skynet::menu::MenuActions;
using skynet::menu::MenuFrame;
using skynet::menu::MenuInput;
using skynet::settings::MenuSettings;
using skynet::menu::MenuSystem;
using skynet::menu::MissionBriefing;
using skynet::menu::MissionTab;
using skynet::menu::MovieClock;
using skynet::menu::MoviePlace;
using skynet::menu::MovieScreen;

const MenuFrame frame(1280, 800);

bool near(double expected, double actual) {
    return std::fabs(expected - actual) <= 1e-9;
}

// The menus' wishes, the movies they ask for kept.
class MovieActions final : public MenuActions {
public:
    void start_game(GameKind, int,
                    const skynet::campaign::Pilot&) override {}
    void begin_mission() override {}
    void resume() override {}
    void restart_mission() override {}
    void quit_to_title() override {}
    void quit() override {}
    void load_game(int) override {}
    bool save_game(int) override { return false; }
    void settings_changed(const MenuSettings&) override {}
    void sound(std::string_view) override {}
    void play_movie(const std::string& name, MoviePlace) override {
        movies.push_back(name);
    }

    std::vector<std::string> movies;
};

enum class Sounding { Silent, Loud };

// Three frames of 4 ticks (740 samples each, 66.6 ms), silent; 40 ticks:
// 0.67 s each. Loud: 0.1 s of a full-scale 11 111 Hz sound.
std::unique_ptr<VidFile> make_movie(int ticks = 4,
                                    Sounding sound = Sounding::Silent) {
    constexpr int samples = 1111;
    Bytes b;
    b.ascii(std::string_view("VID\0", 4)).u8(2);
    for (int v : {3, 2, 1, ticks, 14}) {
        b.u16(v);
    }
    b.u8(0x02).zeros(768);
    if (sound == Sounding::Loud) {
        b.u8(0x7C).u8(0).u8(0).u8(256 - 90).u16(samples);
        for (int i = 0; i < samples; ++i) {
            b.u8(255);
        }
    }
    for (int i = 0; i < 3; ++i) {
        b.u8(0x03).u8(0).u8(0).u8(0x82).u8(i + 1);
    }
    b.u8(0x14);
    const std::vector<std::uint8_t>& bytes = b.data();
    return VidFile::open(std::make_unique<std::istringstream>(
        std::string(bytes.begin(), bytes.end())));
}

bool any_sound(retroeng::audio::Mixer& mixer) {
    std::vector<float> block(retroeng::audio::Mixer::block_frames * 2);
    mixer.mix(block.data(), block.size());
    for (float v : block) {
        if (v != 0.0f) {
            return true;
        }
    }
    return false;
}

void test_clock() {
    MovieClock sound;
    sound.advance(0.1, 0.05);
    CHECK(near(0.05, sound.now()));
    sound.advance(0.1, 0.3);
    CHECK(near(0.3, sound.now()));

    MovieClock wall;
    wall.advance(0.1, std::nullopt);
    wall.advance(0.2, std::nullopt);
    CHECK(near(0.3, wall.now()));

    // No device mixing: past the stall limit the wall clock moves the
    // pictures on.
    MovieClock stalled;
    stalled.advance(0.1, 0.0);
    stalled.advance(0.1, 0.0);
    CHECK(near(0.0, stalled.now()));
    stalled.advance(MovieClock::stall_seconds, 0.0);
    stalled.advance(0.1, 0.0);
    CHECK(near(MovieClock::stall_seconds + 0.1, stalled.now()));
}

void test_plays_to_its_end() {
    MovieActions actions;
    MenuSettings settings;
    MenuSystem menu(actions, settings);
    menu.open_title();
    const auto* title = menu.current();
    int ended = 0;
    auto vid = make_movie();
    const VidFile* shown = vid.get();
    menu.push(new MovieScreen(std::move(vid), nullptr, [&ended] { ++ended; }));
    CHECK_EQ(0, shown->frame());

    menu.update(MenuInput{}, frame, 0.0f);
    menu.update(MenuInput{}, frame, 0.07f);
    CHECK_EQ(1, shown->frame());

    menu.update(MenuInput{}, frame, 0.2f);
    CHECK_EQ(1, ended);
    CHECK(menu.current() == title);
}

void test_any_press_skips() {
    for (int press = 0; press < 5; ++press) {
        MovieActions actions;
        MenuSettings settings;
        MenuSystem menu(actions, settings);
        menu.open_title();
        int ended = 0;
        menu.push(new MovieScreen(make_movie(40), nullptr,
                                  [&ended] { ++ended; }));
        MenuInput input;
        switch (press) {
            case 0:
                input.accept = true;
                input.control = "Return";
                break;
            case 1:
                input.control = "Q";
                break;
            case 2:
                input.back = true;
                input.control = "Escape";
                break;
            case 3:
                input.click = true;
                input.control = "Left mouse";
                break;
            default:
                input.pad_control = "A";
                break;
        }

        menu.update(MenuInput{}, frame, 0.0f);
        menu.update(MenuInput{}, frame, MovieScreen::arm_seconds);
        menu.update(input, frame);
        CHECK_EQ(1, ended);
        CHECK(dynamic_cast<MovieScreen*>(menu.current()) == nullptr);

        // Closed once: a later frame does not end it again.
        menu.update(input, frame);
        CHECK_EQ(1, ended);
    }
}

// The press that won the mission or opened the tab, still down or
// repeating, does not skip it; nor does the keyboard's auto-repeat.
void test_early_and_repeated_presses() {
    MovieActions actions;
    MenuSettings settings;
    MenuSystem menu(actions, settings);
    menu.open_title();
    int ended = 0;
    menu.push(new MovieScreen(make_movie(40), nullptr, [&ended] { ++ended; }));

    MenuInput click;
    click.click = true;
    click.control = "Left mouse";
    MenuInput enter;
    enter.accept = true;
    enter.control = "Return";
    menu.update(click, frame, 0.1f);
    menu.update(enter, frame, 0.3f);
    CHECK_EQ(0, ended);
    CHECK(dynamic_cast<MovieScreen*>(menu.current()) != nullptr);

    MenuInput repeat;
    repeat.accept = true;
    menu.update(repeat, frame, MovieScreen::arm_seconds);
    menu.update(repeat, frame);
    CHECK_EQ(0, ended);
}

// The menus replaced under it (the title opened): no done(), but released
// still runs (the music back); a skip releases once.
void test_released() {
    MovieActions actions;
    MenuSettings settings;
    MenuSystem menu(actions, settings);
    menu.open_title();
    int ended = 0;
    int released = 0;
    auto* screen =
        new MovieScreen(make_movie(40), nullptr, [&ended] { ++ended; });
    screen->released = [&released] { ++released; };
    menu.push(screen);
    menu.open_title();
    CHECK_EQ(0, ended);
    CHECK_EQ(1, released);

    released = 0;
    auto* skipped = new MovieScreen(make_movie(40), nullptr, nullptr);
    skipped->released = [&released] { ++released; };
    menu.push(skipped);
    MenuInput pad;
    pad.pad_control = "A";
    menu.update(MenuInput{}, frame, 0.0f);
    menu.update(MenuInput{}, frame, 1.0f);
    menu.update(pad, frame, 1.0f);
    CHECK_EQ(1, released);
}

// Pushed before a load: the sound waits for the first frame after it, and
// that frame's time (the load's) does not count; a soundtrack plays in place
// of a silent file's.
void test_sound_starts_on_the_first_frame() {
    MovieActions actions;
    MenuSettings settings;
    MenuSystem menu(actions, settings);
    menu.open_title();
    retroeng::audio::Mixer mixer;
    auto vid = make_movie(4, Sounding::Loud);
    const VidFile* shown = vid.get();
    menu.push(new MovieScreen(std::move(vid), &mixer, nullptr));
    CHECK(!any_sound(mixer));

    menu.update(MenuInput{}, frame, 5.0f);
    CHECK_EQ(0, shown->frame());
    CHECK(dynamic_cast<MovieScreen*>(menu.current()) != nullptr);
    CHECK(any_sound(mixer));
    menu.open_title();

    retroeng::audio::Mixer cue_mixer;
    auto* cued = new MovieScreen(make_movie(), &cue_mixer, nullptr);
    cued->soundtrack = std::make_shared<const retroeng::audio::Sound>(
        std::vector<float>(1111, 1.0f), 1, 11025,
        retroeng::audio::Looping::Once);
    menu.push(cued);
    menu.update(MenuInput{}, frame, 0.0f);
    CHECK(any_sound(cue_mixer));
    menu.open_title();
}

// Two movies stopped before the mixer's next block: each sound lives until
// its voice ended (one retired slot let the first go while still named).
void test_two_quick_stops_keep_both_sounds() {
    MovieActions actions;
    MenuSettings settings;
    MenuSystem menu(actions, settings);
    menu.open_title();
    retroeng::audio::Mixer mixer;
    std::vector<std::weak_ptr<const retroeng::audio::Sound>> sounds;
    for (int i = 0; i < 2; ++i) {
        auto* screen = new MovieScreen(make_movie(), &mixer, nullptr);
        auto sound = std::make_shared<const retroeng::audio::Sound>(
            std::vector<float>(1111, 1.0f), 1, 11025,
            retroeng::audio::Looping::Once);
        sounds.push_back(sound);
        screen->soundtrack = std::move(sound);
        menu.push(screen);
        menu.update(MenuInput{}, frame, 0.0f);
        menu.open_title();
    }

    // Not yet mixed: the mixer still names both.
    CHECK(!sounds[0].expired());
    CHECK(!sounds[1].expired());
}

// #88: a voice reads its slot's last sound's position until the mixer takes
// its start; a level's ended sound must not move the pictures on (they
// waited, frozen, for the sound to catch up).
void test_stale_slot_time_is_ignored() {
    MovieActions actions;
    MenuSettings settings;
    MenuSystem menu(actions, settings);
    menu.open_title();

    // One voice: the movie takes the slot a level's 1 s sound ended in.
    retroeng::audio::Mixer mixer(44100, 1);
    mixer.play(std::make_shared<const retroeng::audio::Sound>(
        std::vector<float>(11025, 1.0f), 1, 11025,
        retroeng::audio::Looping::Once));
    for (int i = 0; i < 100; ++i) {
        any_sound(mixer);
    }

    auto vid = make_movie(40, Sounding::Loud);
    const VidFile* shown = vid.get();
    menu.push(new MovieScreen(std::move(vid), &mixer, nullptr));
    menu.update(MenuInput{}, frame, 0.0f);
    menu.update(MenuInput{}, frame, 0.016f);
    CHECK_EQ(0, shown->frame());
    menu.open_title();
}

// #88: BRIEFING clicked again and again. A restart starts before the mixer
// took the last stop, so it lands in the slot of a movie stopped earlier;
// each one still starts on its first picture and moves on with its sound.
void test_restarts_keep_moving() {
    MovieActions actions;
    MenuSettings settings;
    MenuSystem menu(actions, settings);
    menu.open_title();
    retroeng::audio::Mixer mixer;
    constexpr int restarts = 6;
    // ~0.1 s of mixing a step, a second in all.
    constexpr int blocks_a_step = 9;
    constexpr int steps = 10;
    constexpr float step_seconds = 0.1f;
    for (int round = 0; round < restarts; ++round) {
        auto vid = make_movie(40);
        const VidFile* shown = vid.get();
        auto* screen = new MovieScreen(std::move(vid), &mixer, nullptr);
        screen->soundtrack = std::make_shared<const retroeng::audio::Sound>(
            std::vector<float>(3 * 11025, 0.5f), 1, 11025,
            retroeng::audio::Looping::Once);
        menu.push(screen);
        menu.update(MenuInput{}, frame, 0.0f);
        menu.update(MenuInput{}, frame, 0.016f);
        CHECK_EQ(0, shown->frame());

        for (int s = 0; s < steps; ++s) {
            for (int b = 0; b < blocks_a_step; ++b) {
                any_sound(mixer);
            }
            menu.update(MenuInput{}, frame, step_seconds);
        }
        CHECK_EQ(1, shown->frame());

        // A click skips it; the stop reaches the mixer after the restart.
        MenuInput click;
        click.click = true;
        menu.update(click, frame, 0.0f);
    }
}

void test_rows_name_their_movies() {
    using skynet::missions::MissionTable;
    const std::vector<std::string> briefings{"SEQ10", "SEQ20", "SEQ30",
                                             "SEQ40", "SEQ50", "SEQ60",
                                             "SEQ70", "SEQ80"};
    const std::vector<std::string> wins{"",        "1STSCENE", "SEQ30A",
                                        "SUBSINK", "",         "SC2FINL",
                                        "",        "SCENE3"};
    const auto& rows = MissionTable::sky_net().missions();
    CHECK_EQ(briefings.size(), rows.size());
    for (std::size_t i = 0; i < rows.size() && i < briefings.size(); ++i) {
        CHECK_EQ(briefings[i], rows[i].briefing_movie.value_or(""));
        CHECK_EQ(wins[i], rows[i].win_movie.value_or(""));
    }
    for (const auto& m : MissionTable::future_shock().missions()) {
        CHECK((!m.briefing_movie && !m.win_movie));
    }
}

void test_briefing_tab_plays_the_movie() {
    const std::string text = "[EN]\nScout.\n%%%%\n[BR]\n[004]\nLine.\n####\n%%%%\n";
    const auto brief = skynet::formats::Briefing::parse(
        skynet::formats::ByteSpan{
            reinterpret_cast<const std::uint8_t*>(text.data()), text.size()});
    MovieActions actions;
    MenuSettings settings;
    MenuSystem menu(actions, settings);
    MissionBriefing m;
    m.game = GameKind::SkyNet;
    m.mission = 1;
    m.map = 210;
    m.briefing = brief;
    m.movie = "SEQ10";
    auto& screen = menu.open_mission(m);
    CHECK_EQ(std::size_t{1}, actions.movies.size());

    MenuInput down;
    down.down = true;
    menu.update(down, frame);
    CHECK_EQ(1, screen.page());
    screen.open(MissionTab::Briefing);
    CHECK_EQ(std::size_t{2}, actions.movies.size());
    CHECK_EQ(0, screen.page());

    screen.open(MissionTab::Tactical);
    CHECK_EQ(std::size_t{2}, actions.movies.size());
}

// The first open of a mission's briefing plays its movie; a restart's does
// not; the next mission's does.
void test_briefing_movie_autoplays_once() {
    MovieActions actions;
    MenuSettings settings;
    MenuSystem menu(actions, settings);
    const auto brief = [](int mission, const std::string& movie,
                          bool restart = false) {
        MissionBriefing m;
        m.game = GameKind::SkyNet;
        m.mission = mission;
        m.map = 210;
        m.movie = movie;
        m.restart = restart;
        return m;
    };

    menu.open_mission(brief(1, "SEQ10"));
    menu.open_mission(brief(1, "SEQ10", true));
    CHECK((actions.movies == std::vector<std::string>{"SEQ10"}));

    menu.open_mission(brief(2, "SEQ20"));
    CHECK((actions.movies == std::vector<std::string>{"SEQ10", "SEQ20"}));

    // A new game: mission 1 again.
    menu.open_mission(brief(1, "SEQ10"));
    CHECK((actions.movies ==
           std::vector<std::string>{"SEQ10", "SEQ20", "SEQ10"}));

    MovieActions none;
    MenuSystem plain(none, settings);
    MissionBriefing m;
    m.game = GameKind::FutureShock;
    m.mission = 1;
    m.map = 10;
    auto& screen = plain.open_mission(m);
    screen.open(MissionTab::Briefing);
    CHECK(none.movies.empty());
}

}  // namespace

TEST_SUITE("movie") {

TEST_CASE("movie: test clock") {
    test_clock();
}

TEST_CASE("movie: test plays to its end") {
    test_plays_to_its_end();
}

TEST_CASE("movie: test any press skips") {
    test_any_press_skips();
}

TEST_CASE("movie: test early and repeated presses") {
    test_early_and_repeated_presses();
}

TEST_CASE("movie: test released") {
    test_released();
}

TEST_CASE("movie: test sound starts on the first frame") {
    test_sound_starts_on_the_first_frame();
}

TEST_CASE("movie: test two quick stops keep both sounds") {
    test_two_quick_stops_keep_both_sounds();
}

TEST_CASE("movie: test stale slot time is ignored") {
    test_stale_slot_time_is_ignored();
}

TEST_CASE("movie: test restarts keep moving") {
    test_restarts_keep_moving();
}

TEST_CASE("movie: test rows name their movies") {
    test_rows_name_their_movies();
}

TEST_CASE("movie: test briefing tab plays the movie") {
    test_briefing_tab_plays_the_movie();
}

TEST_CASE("movie: test briefing movie autoplays once") {
    test_briefing_movie_autoplays_once();
}

}  // TEST_SUITE

}  // namespace skynet_tests
