// Port of the C# renderer-option tests of package G8b
// (SkyNet.Game.Tests/Menu/{EnhancedOptionsTests,ViewStyleTests}.cs,
// Weapons/WeaponRendererTests.cs at a3ae4102 / 6966becc): ENHANCED OPTIONS'
// TEXTURE FILTER, the original look's sharp upscale, ENGRAVING fitted to
// SkyNET's world, and the bolts lit but shadowless.

#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <vector>

#include "retroeng/render/material.h"
#include "retroeng/render/render_style.h"
#include "ui/menu/enhanced_screen.h"
#include "ui/menu/menu_actions.h"
#include "ui/menu/menu_frame.h"
#include "ui/menu/menu_input.h"
#include "settings/menu_settings.h"
#include "ui/menu/menu_system.h"
#include "ui/menu/view_styles.h"
#include "render/weapons/weapon_renderer.h"
#include "support/test_support.h"

namespace skynet_tests {

namespace {

using retroeng::render::EngravingStyle;
using retroeng::render::RenderStyle;
using retroeng::render::ScaleFilter;
using retroeng::render::TextureFiltering;
using skynet::formats::GameKind;
using skynet::Look;
using skynet::menu::EnhancedScreen;
using skynet::menu::MenuActions;
using skynet::menu::MenuFrame;
using skynet::menu::MenuInput;
using skynet::settings::MenuSettings;
using skynet::menu::MenuSystem;
using skynet::settings::SaveResult;
using skynet::settings::SettingsStore;
using skynet::menu::ViewStyles;

const MenuFrame frame(1280, 800);

// The settings each change hands over.
class SettingsLog final : public MenuActions {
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
    void settings_changed(const MenuSettings& s) override {
        applied.push_back(s);
    }
    void sound(std::string_view) override {}

    std::vector<MenuSettings> applied;
};

void step(MenuSystem& menu, std::string_view row, bool left = false) {
    menu.current()->select(row);
    MenuInput input;
    input.left = left;
    input.right = !left;
    menu.update(input, frame);
}

std::filesystem::path scratch() {
    return unique_temp_dir("skynet_enhanced_g8_tests");
}

void test_texture_filter_steps() {
    // Today's look.
    CHECK(MenuSettings{}.texture_filtering == TextureFiltering::Anisotropic16);

    SettingsLog log;
    MenuSettings settings;
    settings.look = Look::Enhanced;
    MenuSystem menu(log, settings);
    menu.open_title();
    menu.push(new EnhancedScreen());
    auto* screen = dynamic_cast<EnhancedScreen*>(menu.current());
    CHECK(screen != nullptr);
    if (screen == nullptr) {
        return;
    }

    CHECK_EQ(std::string("ANISOTROPIC 16X"), screen->value("filter"));
    std::vector<std::string> seen;
    for (int i = 0; i < 7; ++i) {
        step(menu, "filter");
        seen.push_back(screen->value("filter"));
    }
    const std::vector<std::string> expected{
        "NEAREST",        "BILINEAR",       "TRILINEAR",      "ANISOTROPIC 2X",
        "ANISOTROPIC 4X", "ANISOTROPIC 8X", "ANISOTROPIC 16X"};
    CHECK(seen == expected);

    step(menu, "filter", true);
    CHECK(settings.texture_filtering == TextureFiltering::Anisotropic8);
    CHECK((!log.applied.empty() &&
           log.applied.back().texture_filtering == TextureFiltering::Anisotropic8));

    // BLACK SKY (#83): off by default, one press turns it on.
    CHECK_EQ(std::string("OFF"), screen->value("sky"));
    step(menu, "sky");
    CHECK(settings.black_sky);
    CHECK_EQ(std::string("ON"), screen->value("sky"));

    // Ten rows and the note above EXIT.
    CHECK_EQ(std::size_t{10}, EnhancedScreen::rows.size());
    CHECK(EnhancedScreen::note_rect.bottom() <= EnhancedScreen::exit_rect.y);
    CHECK(EnhancedScreen::row_rect(
              static_cast<int>(EnhancedScreen::rows.size()) - 1)
              .bottom() <= EnhancedScreen::note_rect.y + 1);
}

void test_texture_filter_is_saved() {
    const std::filesystem::path dir = scratch();
    const std::string path = (dir / "filter.json").string();
    MenuSettings s;
    s.texture_filtering = TextureFiltering::Bilinear;
    CHECK(SettingsStore::save(s, path) == SaveResult::Saved);
    CHECK(SettingsStore::load(path).texture_filtering ==
          TextureFiltering::Bilinear);

    // A file from before the row, or with a bad value: ANISOTROPIC 16X.
    const std::string head =
        "{\"format\": \"" + std::string(SettingsStore::format) +
        "\", \"version\": 1, ";
    std::ofstream(path) << head << "\"look\": \"Enhanced\"}";
    const MenuSettings old = SettingsStore::load(path);
    CHECK(old.look == Look::Enhanced);
    CHECK(old.texture_filtering == TextureFiltering::Anisotropic16);
    std::ofstream(path) << head << "\"textureFiltering\": \"Sixteen\"}";
    CHECK(SettingsStore::load(path).texture_filtering ==
          TextureFiltering::Anisotropic16);
    std::filesystem::remove_all(dir);
}

void test_upscale_filter_by_look() {
    MenuSettings s;
    s.look = Look::Original;
    CHECK(s.scale_filter() == ScaleFilter::Sharp);
    s.look = Look::Enhanced;
    CHECK(s.scale_filter() == ScaleFilter::Smooth);
}

void test_engraving_is_a_renderer() {
    // Right: DEFAULT -> RETRO ASCII -> ENGRAVING -> DEFAULT.
    std::vector<std::string> seen;
    RenderStyle style = RenderStyle::Default;
    for (int i = 0; i < 3; ++i) {
        style = ViewStyles::step(style, 1);
        seen.push_back(ViewStyles::name(style));
    }
    const std::vector<std::string> expected{"RETRO ASCII", "ENGRAVING",
                                            "DEFAULT"};
    CHECK(seen == expected);
    CHECK(ViewStyles::style_from("engraving") == RenderStyle::Engraving);

    // The settings keep it; an old file's POINT CLOUD starts as DEFAULT.
    const std::filesystem::path dir = scratch();
    const std::string path = (dir / "engraving.json").string();
    MenuSettings s;
    s.style = RenderStyle::Engraving;
    CHECK(SettingsStore::save(s, path) == SaveResult::Saved);
    CHECK(SettingsStore::load(path).style == RenderStyle::Engraving);
    std::ofstream(path, std::ios::trunc) << R"({ "renderer": "PointCloud" })";
    CHECK(SettingsStore::load(path).style == RenderStyle::Default);
    std::filesystem::remove_all(dir);
}

void test_engraving_is_fitted_to_skynet() {
    const EngravingStyle engraving = ViewStyles::engraving();
    // SkyNET's world is Y-up: the lines run level across walls and slopes.
    CHECK(engraving.up == (retroeng::Vec3{0.0f, 1.0f, 0.0f}));
    // The night maps are dark: brightened, or the print would be solid ink.
    CHECK(engraving.brightness > 0.0f);
    CHECK((engraving.spacing >= EngravingStyle::min_spacing &&
           engraving.spacing <= EngravingStyle::max_spacing));
}

void test_bolts_glow_without_shadow() {
    using skynet::weapons::WeaponRenderer;
    // Lit glows; Material::shadowless keeps it out of the shadow pass.
    CHECK(WeaponRenderer::bolt_shading == retroeng::render::Shading::Lit);
    skynet::ModelMesh::Part part;
    part.first = 0;
    part.count = 3;
    part.material.shading = retroeng::render::Shading::Lit;
    const skynet::ModelMesh::Part bolt = WeaponRenderer::shadowless(part);
    CHECK(bolt.material.shadowless);
    CHECK(!part.material.shadowless);
    retroeng::render::Material expected = part.material;
    expected.shadowless = true;
    CHECK(bolt.material == expected);
    CHECK_EQ(part.count, bolt.count);
}

}  // namespace

TEST_SUITE("enhanced_g8") {

TEST_CASE("enhanced_g8: test texture filter steps") {
    test_texture_filter_steps();
}

TEST_CASE("enhanced_g8: test texture filter is saved") {
    test_texture_filter_is_saved();
}

TEST_CASE("enhanced_g8: test upscale filter by look") {
    test_upscale_filter_by_look();
}

TEST_CASE("enhanced_g8: test engraving is a renderer") {
    test_engraving_is_a_renderer();
}

TEST_CASE("enhanced_g8: test engraving is fitted to skynet") {
    test_engraving_is_fitted_to_skynet();
}

TEST_CASE("enhanced_g8: test bolts glow without shadow") {
    test_bolts_glow_without_shadow();
}

}  // TEST_SUITE

}  // namespace skynet_tests
