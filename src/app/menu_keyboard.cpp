// Port of AppHost.MenuTyping / CloseKeyboard (SkyNet.App/AppHost.cs).

#include "app/menu_keyboard.h"

namespace skynet::app {

void MenuKeyboard::frame(retroeng::platform::TextInputArbiter& arbiter,
                         const KeyboardFrame& now) {
    // No field, or a tap: the field wants text (a hidden keyboard comes back).
    if (!now.wants || now.tapped) {
        state_ = State::Off;
        arbiter.want(this, now.wants);
        return;
    }

    // Shown once and now off: the player hid it; let go so a tap can restart
    // it (the arbiter starts the text input only on a change).
    if (now.shown) {
        state_ = State::Shown;
    } else if (state_ == State::Shown) {
        state_ = State::Closed;
    }

    arbiter.want(this, state_ != State::Closed);
}

void MenuKeyboard::close(retroeng::platform::TextInputArbiter& arbiter) {
    arbiter.want(this, false);
    state_ = State::Off;
}

}  // namespace skynet::app
