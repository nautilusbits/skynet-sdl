// Port of the C# touch tests of package G8b
// (SkyNet.Game.Tests/Hud/{TouchLayoutTests,TouchViewTests}.cs): the
// on-screen controls' places (the engine's grid as defaults, the player's
// places kept to the screen and their sizes, the settings' text), the
// editor's drags, FIRE's aim, and the stick drawn under the finger.

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

#include "retroeng/platform/action_set.h"
#include "retroeng/platform/input.h"
#include "retroeng/platform/touch_controls.h"
#include "retroeng/render/renderer.h"
#include "gameplay/campaign/campaign_controls.h"
#include "ui/hud/touch_layout.h"
#include "ui/hud/touch_view.h"
#include "settings/menu_settings.h"
#include "ui/menu/touch_editor.h"
#include "support/test_support.h"

namespace skynet_tests {

namespace {

using retroeng::Vec2;
using retroeng::platform::ActionSet;
using retroeng::platform::TouchAim;
using retroeng::platform::TouchControls;
using retroeng::platform::TouchPlace;
using retroeng::render::RectF;
using skynet::hud::TouchLayout;
using skynet::hud::TouchRoom;
using skynet::hud::TouchSpot;
using skynet::hud::TouchView;
using skynet::menu::TouchEditor;
using Saved = std::map<std::string, std::string>;

const Vec2 screen{640.0f, 360.0f};
constexpr float side = 50.0f;
const TouchRoom room{screen, side, screen.y};
const std::string fire = "FIRE";
const std::string jump = "JUMP";
const std::string stick(TouchLayout::stick_id);
const std::string pause(TouchLayout::pause_id);

bool near(float expected, float actual, float within = 1e-3f) {
    return std::fabs(expected - actual) <= within;
}

bool near(const Vec2& expected, const Vec2& actual, float within = 1e-3f) {
    return near(expected.x, actual.x, within) &&
           near(expected.y, actual.y, within);
}

Vec2 middle(const RectF& r) {
    return Vec2{r.x + r.width / 2.0f, r.y + r.height / 2.0f};
}

TouchEditor editor() {
    TouchEditor e(Saved{}, {{fire, 0, 0}, {jump, 1, 0}});
    e.measure(room);
    return e;
}

/// Two areas share more than an edge (a pixel's tolerance).
bool overlap(const RectF& a, const RectF& b) {
    const RectF s{a.x + 1.0f, a.y + 1.0f, a.width - 2.0f, a.height - 2.0f};
    return b.x < s.right() && s.x < b.right() && b.y < s.bottom() &&
           s.y < b.bottom();
}

/// A control dragged from its centre by `by`.
void drag(TouchEditor& e, const std::string& id, const Vec2& by) {
    const Vec2 from = middle(e.area_of(id));
    e.press(from);
    e.drag(from + by);
    e.release();
}

std::vector<std::string> keys(const Saved& saved) {
    std::vector<std::string> out;
    for (const auto& [key, value] : saved) {
        out.push_back(key);
    }
    return out;
}

void test_grid_matches_the_engine() {
    // The engine's grid: margin 0.18 of a button, rows over the bottom 20 %
    // (the radar's room).
    const float margin = 0.18f * side;
    const float step = side + margin;
    const Vec2 centre =
        TouchLayout::centre(TouchLayout::grid(1, 2), screen, side);
    CHECK(near(screen.x - margin - side / 2.0f - step, centre.x));
    CHECK(near(0.8f * screen.y - side / 2.0f - 2.0f * step, centre.y));
}

void test_spot_keeps_to_the_nearer_corner() {
    const TouchSpot spot =
        TouchLayout::spot_at(fire, Vec2{600.0f, 300.0f}, 1.0f, room);
    CHECK(spot.place.anchor == (Vec2{1.0f, 1.0f}));
    CHECK(near(Vec2{-0.8f, -1.2f}, spot.place.offset));

    // The same distance from the corner on a wider screen, in button sides.
    const Vec2 wide{800.0f, 360.0f};
    CHECK(near(Vec2{760.0f, 300.0f}, TouchLayout::centre(spot, wide, side)));
}

void test_spot_stays_on_the_screen() {
    const TouchSpot spot =
        TouchLayout::spot_at(fire, Vec2{-100.0f, 900.0f}, 2.0f, room);
    CHECK(near(Vec2{side, screen.y - side},
               TouchLayout::centre(spot, screen, side)));
}

void test_size_is_kept_in_range() {
    const Vec2 at{320.0f, 180.0f};
    CHECK(near(TouchLayout::min_size,
               TouchLayout::spot_at(fire, at, 0.1f, room).size));
    CHECK(near(TouchLayout::max_size,
               TouchLayout::spot_at(fire, at, 5.0f, room).size));
    CHECK(near(1.3f, TouchLayout::spot_at(fire, at, 1.3f, room).size));
}

void test_saved_text_round_trips() {
    TouchLayout layout{Saved{}};
    const TouchSpot spot =
        TouchLayout::spot_at(fire, Vec2{100.0f, 120.0f}, 1.5f, room);
    layout.set(fire, spot);
    const TouchLayout again{layout.save()};
    CHECK(spot == again.spot_of(fire, TouchLayout::grid(0, 0)));
    CHECK(TouchLayout::grid(1, 0) ==
          again.spot_of(jump, TouchLayout::grid(1, 0)));
}

void test_broken_text_is_the_default() {
    for (const char* text : {"1,1,-1,-1", "2,1,-1,-1,1", "1,1,x,-1,1",
                             "1,1,-1,-1,9", "1,1,-999,-1,1"}) {
        const TouchLayout layout{Saved{{fire, text}}};
        CHECK(TouchLayout::grid(0, 0) ==
              layout.spot_of(fire, TouchLayout::grid(0, 0)));
        CHECK(layout.save().empty());
    }
}

void test_stick_is_floating_until_placed() {
    TouchLayout layout{Saved{}};
    CHECK(!layout.stick().has_value());
    layout.set(stick,
               TouchLayout::spot_at(stick, Vec2{100.0f, 250.0f}, 1.0f, room));
    CHECK(layout.stick().has_value());
    layout.reset();
    CHECK(!layout.stick().has_value());
}

void test_slot_is_placed() {
    const TouchLayout layout{Saved{}};
    const retroeng::platform::TouchSlot slot = layout.slot(3, fire, 0, 0);
    CHECK(slot.place == TouchLayout::grid(0, 0).place);
    CHECK_EQ(1.0f, slot.size);
}

void test_spot_stays_above_the_panel() {
    // A panel from y 300: a 1.3 button snaps its bottom to the panel's top.
    TouchRoom panel = room;
    panel.floor = 300.0f;
    const TouchSpot spot =
        TouchLayout::spot_at(fire, Vec2{600.0f, 340.0f}, 1.3f, panel);
    CHECK(near(300.0f - 1.3f * side / 2.0f,
               TouchLayout::centre(spot, screen, side).y));
}

void test_pause_default_matches_the_engine() {
    // The engine's pause: the grid's top-right square, margin 0.18 of a
    // button from both edges.
    const float margin = 0.18f * side;
    const Vec2 centre =
        TouchLayout::centre(TouchLayout::pause_default(), screen, side);
    CHECK(near(Vec2{screen.x - margin - side / 2.0f, margin + side / 2.0f},
               centre));
}

void test_apply_puts_the_places_on_the_engine() {
    ActionSet actions;
    const int fire_action = actions.add("Fire");
    actions.add_touch(fire_action, fire, 0, 0)
        .add_touch(actions.add("Jump"), jump, 1, 0);
    TouchControls touch;
    // A layout saved before the stick could be resized: size 1.
    const TouchLayout layout{Saved{{fire, "0,1,2,-2,1.5"},
                                   {pause, "0,0,1,1,0.8"},
                                   {stick, "0,1,2,-3,1"}}};

    layout.apply(actions, &touch);
    CHECK(actions.touch()[0].place ==
          (TouchPlace{Vec2{0.0f, 1.0f}, Vec2{2.0f, -2.0f}}));
    CHECK_EQ(1.5f, actions.touch()[0].size);
    CHECK(actions.touch()[1].place == TouchLayout::grid(1, 0).place);
    CHECK(touch.pause_place == (TouchPlace{Vec2{0.0f, 0.0f}, Vec2{1.0f, 1.0f}}));
    CHECK(near(0.8f, touch.pause_size));
    CHECK(touch.fixed_stick ==
          (TouchPlace{Vec2{0.0f, 1.0f}, Vec2{2.0f, -3.0f}}));
    CHECK_EQ(1.0f, touch.stick_scale());

    // Every default back: the grid, the top-right pause, a floating stick.
    TouchLayout{Saved{}}.apply(actions, &touch);
    CHECK(actions.touch()[0].place == TouchLayout::grid(0, 0).place);
    CHECK(!touch.pause_place.has_value());
    CHECK(!touch.fixed_stick.has_value());
}

void test_only_fire_aims() {
    const auto controls = skynet::campaign::CampaignControls::create();
    std::vector<std::string> aiming;
    for (const retroeng::platform::TouchSlot& s : controls.actions.touch()) {
        if (s.aim == TouchAim::Look) {
            aiming.push_back(s.label);
        }
    }
    CHECK(aiming == std::vector<std::string>{fire});
}

void test_apply_keeps_the_aim() {
    auto controls = skynet::campaign::CampaignControls::create();
    TouchControls touch;
    TouchLayout{Saved{{fire, "0,1,2,-2,1.5"}}}.apply(controls.actions, &touch);
    bool aims = false;
    for (const retroeng::platform::TouchSlot& s : controls.actions.touch()) {
        if (s.label == fire) {
            aims = s.aim == TouchAim::Look;
        }
    }
    CHECK(aims);
}

void test_fit_brings_a_hand_edited_spot_back() {
    // 90 buttons left of the right edge: past a 640-pixel screen.
    TouchLayout layout{Saved{{fire, "1,1,-90,-1,1"}}};
    layout.fit(room);
    const Vec2 centre = TouchLayout::centre(
        layout.spot_of(fire, TouchLayout::grid(0, 0)), screen, side);
    CHECK(near(side / 2.0f, centre.x));
}

void test_stick_size_alone_loads() {
    struct Case {
        const char* text;
        float scale;
    };
    for (const Case& c : {Case{"1.3", 1.3f}, Case{"9", 1.0f}, Case{"x", 1.0f}}) {
        TouchControls touch;
        ActionSet actions;
        TouchLayout{Saved{{stick, c.text}}}.apply(actions, &touch);
        CHECK(!touch.fixed_stick.has_value());
        CHECK(near(c.scale, touch.stick_scale()));
    }
}

void test_editor_drags_a_control_and_saves() {
    TouchEditor e = editor();
    const RectF area = e.area_of(fire);
    const Vec2 from = middle(area);
    e.press(from);
    e.drag(from - Vec2{200.0f, 0.0f});
    e.release();

    CHECK(e.selected() == fire);
    CHECK(near(area.x - 200.0f, e.area_of(fire).x, 0.01f));
    CHECK(e.changed());
    CHECK(e.layout().save().count(fire) == 1);
}

void test_editor_grows_the_selected_and_resets() {
    TouchEditor e = editor();
    const RectF area = e.area_of(fire);
    e.press(Vec2{area.x + 2.0f, area.y + 2.0f});
    e.release();
    CHECK(e.use(TouchEditor::Tool::Bigger) == TouchEditor::Outcome::Editing);
    CHECK(e.area_of(fire).width > area.width);

    e.use(TouchEditor::Tool::Reset);
    CHECK(area == e.area_of(fire));
    CHECK(!e.changed());
}

void test_editor_tap_does_not_move() {
    // A tap's wobble (under the drag start) selects but leaves the stick
    // floating.
    TouchEditor e = editor();
    const Vec2 from = middle(e.area_of(stick));
    e.press(from);
    e.drag(from + Vec2{5.0f, 5.0f});
    e.release();

    CHECK(e.selected() == stick);
    CHECK(!e.layout().stick().has_value());
    CHECK(!e.changed());
}

void test_editor_resets_the_selected_then_all() {
    TouchEditor e = editor();
    drag(e, fire, Vec2{-200.0f, 0.0f});
    drag(e, jump, Vec2{0.0f, -100.0f});

    // JUMP selected: only JUMP goes back; again: every control.
    e.use(TouchEditor::Tool::Reset);
    CHECK(keys(e.layout().save()) == std::vector<std::string>{fire});
    e.use(TouchEditor::Tool::Reset);
    CHECK(e.layout().save().empty());
}

void test_editor_keeps_the_selection_on_an_empty_tap() {
    TouchEditor e = editor();
    const RectF area = e.area_of(fire);
    e.press(Vec2{area.x + 2.0f, area.y + 2.0f});
    e.release();
    e.press(Vec2{320.0f, 180.0f});
    e.release();

    CHECK(e.selected() == fire);
    e.use(TouchEditor::Tool::Bigger);
    CHECK(e.area_of(fire).width > area.width);
}

void test_editor_reset_stands_apart_from_save() {
    const TouchEditor e = editor();
    const auto& tools = e.tools();
    CHECK(tools[0].tool == TouchEditor::Tool::Reset);
    CHECK(tools[1].area.left() - tools[0].area.right() >
          tools[2].area.left() - tools[1].area.right());
}

void test_editor_resizes_the_stick() {
    TouchEditor e = editor();
    const RectF area = e.area_of(stick);
    e.press(middle(area));
    e.release();
    e.use(TouchEditor::Tool::Bigger);
    CHECK(e.area_of(stick).width > area.width);
}

void test_editor_resizes_a_floating_stick_without_placing_it() {
    TouchEditor e = editor();
    e.press(middle(e.area_of(stick)));
    e.release();
    e.use(TouchEditor::Tool::Bigger);
    CHECK(!e.layout().stick().has_value());
    CHECK(e.changed());

    // Saved as a size alone: it loads back floating, at its scale.
    ActionSet actions;
    TouchControls touch;
    TouchLayout{e.layout().save()}.apply(actions, &touch);
    CHECK(!touch.fixed_stick.has_value());
    CHECK(near(1.1f, touch.stick_scale()));

    e.use(TouchEditor::Tool::Reset);
    CHECK(e.layout().save().empty());
}

void test_editor_keeps_buttons_off_the_pause() {
    // FIRE dragged onto the pause button stops beside it.
    TouchEditor e = editor();
    const RectF pause_area = e.area_of(pause);
    const RectF fire_area = e.area_of(fire);
    drag(e, fire,
         Vec2{pause_area.x - fire_area.x, pause_area.y - fire_area.y});
    CHECK(!overlap(e.area_of(fire), pause_area));

    // Grown next to it, it still stays off.
    for (int i = 0; i < 10; ++i) {
        e.use(TouchEditor::Tool::Bigger);
    }
    CHECK(!overlap(e.area_of(fire), pause_area));
}

void test_editor_keeps_the_pause_off_buttons() {
    TouchEditor e = editor();
    const RectF pause_area = e.area_of(pause);
    const RectF fire_area = e.area_of(fire);
    drag(e, pause,
         Vec2{fire_area.x - pause_area.x, fire_area.y - pause_area.y});
    CHECK(!overlap(e.area_of(pause), e.area_of(fire)));

    for (int i = 0; i < 10; ++i) {
        e.use(TouchEditor::Tool::Bigger);
    }
    CHECK(!overlap(e.area_of(pause), e.area_of(fire)));
}

void test_editor_moves_the_pause_button() {
    TouchEditor e = editor();
    const std::vector<std::string> ids = e.ids();
    CHECK(std::find(ids.begin(), ids.end(), pause) != ids.end());
    const RectF area = e.area_of(pause);
    CHECK(near(screen.x - 0.18f * side, area.right()));

    drag(e, pause, Vec2{-300.0f, 0.0f});
    CHECK(near(area.x - 300.0f, e.area_of(pause).x, 0.01f));
    CHECK(e.layout().save().count(pause) == 1);
}

void test_editor_tools_come_first() {
    TouchEditor e = editor();
    const TouchEditor::ToolArea last = e.tools().back();
    CHECK(last.tool == TouchEditor::Tool::Save);
    CHECK(e.press(Vec2{last.area.x + 1.0f, last.area.y + 1.0f}) ==
          TouchEditor::Outcome::Saved);
}

void test_touched_stick_is_drawn_under_the_finger() {
    // The phone's window (its frame is 2138x954 at a render scale): fingers
    // come in window pixels.
    const Vec2 window{2376.0f, 1060.0f};
    ActionSet actions;
    TouchControls touch;
    touch.set_actions(&actions);
    retroeng::platform::Input input(&actions);
    const Vec2 finger{400.0f, 700.0f};
    touch.down(1, finger, window, input);

    const auto [centre, knob] = TouchView::stick_drawn(touch, window);
    const Vec2 expected =
        finger * (retroeng::render::Renderer::canvas_height / window.y);
    CHECK(near(expected, centre, 0.01f));
    CHECK(centre == knob);
}

void test_settings_keep_the_layout() {
    using skynet::settings::MenuSettings;
    using skynet::settings::SettingsStore;
    MenuSettings s;
    s.touch_layout[fire] = "1,1,-1.2,-2.5,1.3";
    s.touch_layout[stick] = "1.1";
    CHECK(SettingsStore::serialize(s).find("\"touchLayout\"") !=
          std::string::npos);

    const std::filesystem::path folder = unique_temp_dir("skynet_touch_tests");
    const std::filesystem::path path = folder / "settings.json";
    CHECK(SettingsStore::save(s, path.string()) ==
          skynet::settings::SaveResult::Saved);
    CHECK(SettingsStore::load(path.string()).touch_layout == s.touch_layout);
    std::filesystem::remove_all(folder);
}

}  // namespace

TEST_SUITE("touch") {

TEST_CASE("touch: test grid matches the engine") {
    test_grid_matches_the_engine();
}

TEST_CASE("touch: test spot keeps to the nearer corner") {
    test_spot_keeps_to_the_nearer_corner();
}

TEST_CASE("touch: test spot stays on the screen") {
    test_spot_stays_on_the_screen();
}

TEST_CASE("touch: test size is kept in range") {
    test_size_is_kept_in_range();
}

TEST_CASE("touch: test saved text round trips") {
    test_saved_text_round_trips();
}

TEST_CASE("touch: test broken text is the default") {
    test_broken_text_is_the_default();
}

TEST_CASE("touch: test stick is floating until placed") {
    test_stick_is_floating_until_placed();
}

TEST_CASE("touch: test slot is placed") {
    test_slot_is_placed();
}

TEST_CASE("touch: test spot stays above the panel") {
    test_spot_stays_above_the_panel();
}

TEST_CASE("touch: test pause default matches the engine") {
    test_pause_default_matches_the_engine();
}

TEST_CASE("touch: test apply puts the places on the engine") {
    test_apply_puts_the_places_on_the_engine();
}

TEST_CASE("touch: test only fire aims") {
    test_only_fire_aims();
}

TEST_CASE("touch: test apply keeps the aim") {
    test_apply_keeps_the_aim();
}

TEST_CASE("touch: test fit brings a hand edited spot back") {
    test_fit_brings_a_hand_edited_spot_back();
}

TEST_CASE("touch: test stick size alone loads") {
    test_stick_size_alone_loads();
}

TEST_CASE("touch: test editor drags a control and saves") {
    test_editor_drags_a_control_and_saves();
}

TEST_CASE("touch: test editor grows the selected and resets") {
    test_editor_grows_the_selected_and_resets();
}

TEST_CASE("touch: test editor tap does not move") {
    test_editor_tap_does_not_move();
}

TEST_CASE("touch: test editor resets the selected then all") {
    test_editor_resets_the_selected_then_all();
}

TEST_CASE("touch: test editor keeps the selection on an empty tap") {
    test_editor_keeps_the_selection_on_an_empty_tap();
}

TEST_CASE("touch: test editor reset stands apart from save") {
    test_editor_reset_stands_apart_from_save();
}

TEST_CASE("touch: test editor resizes the stick") {
    test_editor_resizes_the_stick();
}

TEST_CASE("touch: test editor resizes a floating stick without placing it") {
    test_editor_resizes_a_floating_stick_without_placing_it();
}

TEST_CASE("touch: test editor keeps buttons off the pause") {
    test_editor_keeps_buttons_off_the_pause();
}

TEST_CASE("touch: test editor keeps the pause off buttons") {
    test_editor_keeps_the_pause_off_buttons();
}

TEST_CASE("touch: test editor moves the pause button") {
    test_editor_moves_the_pause_button();
}

TEST_CASE("touch: test editor tools come first") {
    test_editor_tools_come_first();
}

TEST_CASE("touch: test touched stick is drawn under the finger") {
    test_touched_stick_is_drawn_under_the_finger();
}

TEST_CASE("touch: test settings keep the layout") {
    test_settings_keep_the_layout();
}

}  // TEST_SUITE

}  // namespace skynet_tests
