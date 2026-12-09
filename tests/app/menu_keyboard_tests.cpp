// MenuKeyboard: the phone keyboard for the menus' text fields.

#include <vector>

#include "app/menu_keyboard.h"
#include "support/test_support.h"

namespace skynet_tests {
namespace {

using retroeng::platform::TextInputArbiter;
using skynet::app::KeyboardFrame;
using skynet::app::MenuKeyboard;

// The text input's starts (true) and stops (false), as SDL would get them.
struct Recorder {
    std::vector<bool> calls;
    TextInputArbiter arbiter{[this](bool on) { calls.push_back(on); }};
};

// The pilot dialog opens: the keyboard comes up; it closes: the keyboard goes.
void test_field_starts_and_stops_text() {
    Recorder r;
    MenuKeyboard keyboard;

    keyboard.frame(r.arbiter, KeyboardFrame{true, false, false});
    CHECK(r.arbiter.active());
    CHECK_EQ(std::size_t{1}, r.calls.size());

    keyboard.frame(r.arbiter, KeyboardFrame{true, false, true});
    CHECK_EQ(std::size_t{1}, r.calls.size());

    keyboard.frame(r.arbiter, KeyboardFrame{false, false, true});
    CHECK(!r.arbiter.active());
}

// The player hides the keyboard: it stays down until a tap on the dialog.
void test_tap_raises_hidden_keyboard() {
    Recorder r;
    MenuKeyboard keyboard;
    keyboard.frame(r.arbiter, KeyboardFrame{true, false, false});
    keyboard.frame(r.arbiter, KeyboardFrame{true, false, true});

    keyboard.frame(r.arbiter, KeyboardFrame{true, false, false});
    keyboard.frame(r.arbiter, KeyboardFrame{true, false, false});
    CHECK(!r.arbiter.active());

    const std::size_t before = r.calls.size();
    keyboard.frame(r.arbiter, KeyboardFrame{true, true, false});
    CHECK(r.arbiter.active());
    CHECK_EQ(before + 1, r.calls.size());
    CHECK((!r.calls.empty() && r.calls.back()));
}

// A game starts from the dialog: the keyboard goes at once.
void test_close_stops_text() {
    Recorder r;
    MenuKeyboard keyboard;
    keyboard.frame(r.arbiter, KeyboardFrame{true, false, false});

    keyboard.close(r.arbiter);
    CHECK(!r.arbiter.active());
    CHECK((!r.calls.empty() && !r.calls.back()));
}

}  // namespace

TEST_SUITE("menu_keyboard") {

TEST_CASE("menu_keyboard: test field starts and stops text") {
    test_field_starts_and_stops_text();
}

TEST_CASE("menu_keyboard: test tap raises hidden keyboard") {
    test_tap_raises_hidden_keyboard();
}

TEST_CASE("menu_keyboard: test close stops text") {
    test_close_stops_text();
}

}  // TEST_SUITE

}  // namespace skynet_tests
