// Play > Preview reads the player's game settings, never writes them: his
// keys and mouse reach the preview's input.

#include "support/test_support.h"

#include <filesystem>
#include <optional>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "retroeng/platform/input.h"
#include "editor/preview_settings.h"
#include "gameplay/campaign/campaign_controls.h"
#include "settings/menu_settings.h"

namespace skynet_tests {
namespace {

namespace fs = std::filesystem;
using skynet::campaign::CampaignControls;
using skynet::settings::MenuSettings;
using skynet::settings::SettingsStore;
namespace preview_settings = skynet::editor::preview_settings;

std::string bytes_of(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    std::ostringstream text;
    text << in.rdbuf();
    return text.str();
}

// His mouse, inverted look and keys apply; the file stays byte for byte.
void reads_his_settings() {
    const fs::path file = unique_temp_dir("preview_settings") / "s.json";
    MenuSettings his;
    his.mouse_h = 1;
    his.mouse_invert_y = true;
    his.bindings["Forward"] = {"I"};
    REQUIRE(SettingsStore::save(his, file.u8string()) ==
            skynet::settings::SaveResult::Saved);
    const std::string before = bytes_of(file);

    CampaignControls controls = CampaignControls::create();
    retroeng::platform::Input input(&controls.actions);
    preview_settings::apply(preview_settings::load(file.u8string()), input);

    CHECK(input.mouse_scale_x() > 1.0f);
    CHECK(input.invert_mouse());
    const std::vector<std::string> keys = input.bindings(controls.forward);
    CHECK_EQ(std::vector<std::string>{"I"}, keys);
    CHECK_EQ(before, bytes_of(file));
}

// No file: the game's defaults, nothing written.
void no_file_keeps_defaults() {
    const fs::path file = unique_temp_dir("preview_settings") / "none.json";
    CampaignControls controls = CampaignControls::create();
    retroeng::platform::Input input(&controls.actions);
    preview_settings::apply(preview_settings::load(file.u8string()), input);
    preview_settings::apply(preview_settings::load(std::nullopt), input);

    CHECK_EQ(1.0f, input.mouse_scale_x());
    CHECK(!input.invert_mouse());
    CHECK_EQ(2, static_cast<int>(input.bindings(controls.forward).size()));
    CHECK(!fs::exists(file));
}

}  // namespace

TEST_SUITE("preview_settings") {

TEST_CASE("preview_settings: reads his settings") { reads_his_settings(); }

TEST_CASE("preview_settings: no file keeps the defaults") {
    no_file_keeps_defaults();
}

}  // TEST_SUITE

}  // namespace skynet_tests
