#include "app/menu_script.h"

#include <algorithm>
#include <cstddef>
#include <cstdio>
#include <exception>
#include <memory>
#include <optional>
#include <utility>

#include "retroeng/core/dev_console.h"
#include "retroeng/core/log.h"
#include "retroeng/platform/gamepad_map.h"
#include "retroeng/platform/input.h"

#include "gameplay/campaign/campaign_controls.h"
#include "ui/menu/menu_system.h"

namespace skynet::app {

namespace {

using retroeng::Log;
using retroeng::platform::Input;
using retroeng::platform::MenuKey;

/// `text` without the blanks around it.
std::string trimmed(const std::string& text) {
    const std::size_t first = text.find_first_not_of(" \t");
    if (first == std::string::npos) {
        return std::string();
    }
    const std::size_t last = text.find_last_not_of(" \t");
    return text.substr(first, last - first + 1);
}

/// A step's count; 0 for none or less.
int count_of(const std::string& arg) {
    try {
        return std::max(0, std::stoi(arg));
    } catch (const std::exception&) {
        return 0;
    }
}

}  // namespace

MenuScript::MenuScript(std::string_view text, Hands hands)
    : hands_(std::move(hands)) {
    while (!text.empty()) {
        const std::size_t semi = text.find(';');
        std::string step = trimmed(std::string(text.substr(
            0, semi == std::string_view::npos ? text.size() : semi)));
        if (!step.empty()) {
            steps_.push_back(std::move(step));
        }
        text = semi == std::string_view::npos ? std::string_view()
                                              : text.substr(semi + 1);
    }
}

void MenuScript::step() {
    if (steps_.empty() || wait_-- > 0 ||
        std::chrono::steady_clock::now() < sleep_until_) {
        return;
    }

    const std::string step = std::move(steps_.front());
    steps_.pop_front();
    const std::size_t space = step.find(' ');
    const std::string verb =
        space == std::string::npos ? step : step.substr(0, space);
    const std::string arg = trimmed(
        space == std::string::npos ? std::string() : step.substr(space + 1));
    Log::info("Menu", "Menu script: " + step);

    if (press(verb) || control(verb, arg) || hold(verb, arg)) {
        return;
    }

    if (verb == "select") {
        if (menu::MenuScreen* screen = hands_.menu.current()) {
            screen->select(arg);
        }
    } else if (verb == "type") {
        hands_.input.type(arg);
    } else if (verb == "run") {
        // A command may change what a frame build reads (the level, the look).
        hands_.hold_frames();
        for (const std::string& line : hands_.console.run(arg)) {
            std::printf("%s\n", line.c_str());
        }
    } else if (verb == "die") {
        hands_.kill();
    } else if (verb == "print") {
        print();
    } else if (verb == "shot") {
        hands_.shot(arg);
    } else if (verb == "quit") {
        hands_.quit();
    }
}

bool MenuScript::press(const std::string& verb) {
    Input& input = hands_.input;
    if (verb == "up") {
        input.press(MenuKey::Up);
    } else if (verb == "down") {
        input.press(MenuKey::Down);
    } else if (verb == "left") {
        input.press(MenuKey::Left);
    } else if (verb == "right") {
        input.press(MenuKey::Right);
    } else if (verb == "accept") {
        input.press(MenuKey::Accept);
    } else if (verb == "back") {
        input.press(MenuKey::Back);
    } else if (verb == "esc") {
        input.press(hands_.controls.pause);
        input.press(MenuKey::Back);
    } else {
        return false;
    }
    return true;
}

bool MenuScript::control(const std::string& verb, const std::string& arg) {
    Input& input = hands_.input;
    if (verb == "key") {
        // A game key by its action name (F6 "Quick save", F7 "Quick load").
        const int key = hands_.controls.actions.find(arg);
        if (key >= 0) {
            input.press(key);
        }
    } else if (verb == "hold" || verb == "release") {
        // A game key held down (or let go) across frames ("Turn left").
        const int held = hands_.controls.actions.find(arg);
        if (held >= 0) {
            input.hold(held, verb == "hold" ? Input::State::Down
                                            : Input::State::Up);
        }
    } else if (verb == "pad") {
        // A gamepad button pressed and let go by its name ("A", "RT").
        if (const std::optional<retroeng::platform::PadButton> button =
                retroeng::platform::gamepad_map::parse(arg)) {
            input.hold_pad(*button, Input::State::Down);
            input.hold_pad(*button, Input::State::Up);
        }
    } else {
        return false;
    }
    return true;
}

bool MenuScript::hold(const std::string& verb, const std::string& arg) {
    if (verb == "wait") {
        wait_ = count_of(arg);
    } else if (verb == "sleep") {
        // Wall-clock milliseconds (a network peer's pace, which frames do not
        // keep offscreen).
        sleep_until_ = std::chrono::steady_clock::now() +
                       std::chrono::milliseconds(count_of(arg));
    } else {
        return false;
    }
    return true;
}

void MenuScript::print() const {
    std::string stack;
    for (const std::unique_ptr<menu::MenuScreen>& screen :
         hands_.menu.stack()) {
        if (!stack.empty()) {
            stack += " > ";
        }
        stack += screen->name();
    }
    const menu::MenuScreen* screen = hands_.menu.current();
    const menu::MenuItem* item =
        screen != nullptr ? screen->highlighted() : nullptr;
    Log::info("Menu", "Menu: [" + stack + "] highlight " +
                          (item != nullptr ? item->id() : std::string("-")) +
                          hands_.state());
}

}  // namespace skynet::app
