#pragma once

// Port of SkyNet.App/PlatformHooks.cs: what a platform's own code plugs into
// the game before GameMain::run() (GameActivity on Android); unset on the
// desktop, where it is a no-op.

#include <functional>

namespace skynet::app {

class PlatformHooks {
public:
    /// The window's brightness: 0..1. Called from the game's thread; nullopt
    /// lets the system's own brightness stand.
    static std::function<void(float)> window_brightness;
};

}  // namespace skynet::app
