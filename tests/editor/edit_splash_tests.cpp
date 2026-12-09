// Port of SkyNet.Edit.Tests/SplashTests.cs: the editor's splash is the
// engine's SplashWindow with the editor's name and version line, its stages
// shown in order and its close run once.

#include "support/test_support.h"

#include <string>
#include <vector>

#include "editor/editor_versions.h"
#include "editor/splash_screen.h"
#include "formats/game_data.h"

namespace skynet_tests {
namespace {

using skynet::editor::EditorVersions;
using skynet::editor::SplashScreen;
using skynet::formats::GameKind;

bool ends_with(const std::string& text, const std::string& tail) {
    return text.size() >= tail.size() &&
           text.compare(text.size() - tail.size(), tail.size(), tail) == 0;
}

// "SkyNetEdit" over "v1.6.2 (2026-11-10) - RetroEng 0.66.1" (the engine's
// font draws them in capitals), Future Shock's data named.
void splash_lines_are_cs() {
    CHECK_EQ(std::string("SkyNetEdit"), std::string(SplashScreen::title));
    CHECK_EQ("v" + EditorVersions::editor() + " (" +
                 EditorVersions::build_date() + ") - RetroEng " +
                 EditorVersions::engine(),
             SplashScreen::version(GameKind::SkyNet));
    CHECK(ends_with(SplashScreen::version(GameKind::FutureShock),
                    " - Future Shock"));
}

// Each stage presents its status; close runs once, later steps do nothing.
void splash_steps_then_closes() {
    std::vector<std::string> presented;
    int closed = 0;
    SplashScreen splash(
        [&presented](const std::string& status) {
            presented.push_back(status);
        },
        [&closed] { ++closed; });
    splash.step(SplashScreen::data);
    splash.step(SplashScreen::renderer);
    splash.close();
    splash.close();
    splash.step(SplashScreen::map);

    CHECK_EQ(std::size_t{2}, presented.size());
    CHECK_EQ(std::string("Starting the renderer..."), presented.back());
    CHECK_EQ(1, closed);
    CHECK(!splash.is_open());
}

}  // namespace

TEST_SUITE("edit_splash") {

TEST_CASE("edit_splash: splash lines are cs") {
    splash_lines_are_cs();
}

TEST_CASE("edit_splash: splash steps then closes") {
    splash_steps_then_closes();
}

}  // TEST_SUITE

}  // namespace skynet_tests
