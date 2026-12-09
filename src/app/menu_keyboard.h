#pragma once

// The phone keyboard for a menu's text field and the chat line. SDL's text
// input (Android's on-screen keyboard) runs while they want text and stops
// when they let go. The player may hide the keyboard over the field: it then
// stays down until a tap asks for it again or the field lets go.
//
//   wants ──► Shown ──(player hides it)──► Closed ──(tap)──► Shown
//     └──── no longer wants, or a game starts ────► Off (stopped)

#include "retroeng/platform/text_input_arbiter.h"

namespace skynet::app {

/// A frame's facts for the keyboard.
struct KeyboardFrame {
    /// A menu's text field or the chat line wants typed text.
    bool wants = false;
    /// A tap or click this frame: asks for a hidden keyboard again.
    bool tapped = false;
    /// SDL's text input runs (false after the player hid the keyboard).
    bool shown = false;
};

class MenuKeyboard {
public:
    /// Wants text through `arbiter` (owner: this) for the frame.
    void frame(retroeng::platform::TextInputArbiter& arbiter,
               const KeyboardFrame& now);

    /// Lets go now: a game starting from the dialog puts the keyboard away
    /// before the load, not at the next menu frame.
    void close(retroeng::platform::TextInputArbiter& arbiter);

private:
    enum class State { Off, Shown, Closed };

    State state_ = State::Off;
};

}  // namespace skynet::app
