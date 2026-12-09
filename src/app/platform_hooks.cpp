// Port of SkyNet.App/PlatformHooks.cs.

#include "app/platform_hooks.h"

namespace skynet::app {

std::function<void(float)> PlatformHooks::window_brightness;

}  // namespace skynet::app
