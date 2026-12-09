#pragma once

// --menu-script: the run's own hands on the menus and the console, one step a
// frame (AppHost.Commands.cs, StepMenuScript).
//
//   "down;accept;wait 30;shot a.bmp;quit" --> step a frame --> Input's presses,
//                                                             the hooks below

#include <chrono>
#include <deque>
#include <functional>
#include <string>
#include <string_view>

namespace retroeng::commands {
class DevConsole;
}
namespace retroeng::platform {
class Input;
}

namespace skynet::campaign {
class CampaignControls;
}
namespace skynet::menu {
class MenuSystem;
}

namespace skynet::app {

class MenuScript {
public:
    /// What the script works on; the hooks are the game's.
    struct Hands {
        retroeng::platform::Input& input;
        campaign::CampaignControls& controls;
        menu::MenuSystem& menu;
        retroeng::commands::DevConsole& console;
        /// Before a console line: it may change what a frame build reads.
        std::function<void()> hold_frames;
        /// `die`: the soldier's end.
        std::function<void()> kill;
        /// `print`'s state of the game.
        std::function<std::string()> state;
        /// `shot`: the next frame into a file.
        std::function<void(const std::string&)> shot;
        std::function<void()> quit;
    };

    /// `text`: the steps, ';' apart.
    MenuScript(std::string_view text, Hands hands);

    /// Once a frame: the next step, unless a wait or a sleep holds it.
    void step();

private:
    /// A press of a menu's key; false: no such verb.
    bool press(const std::string& verb);
    /// A game key or pad button by its name; false: no such verb.
    bool control(const std::string& verb, const std::string& arg);
    /// wait / sleep; false: no such verb.
    bool hold(const std::string& verb, const std::string& arg);
    /// The menus' stack and the game's state, into the log.
    void print() const;

    Hands hands_;
    std::deque<std::string> steps_;
    int wait_ = 0;
    std::chrono::steady_clock::time_point sleep_until_{};
};

}  // namespace skynet::app
