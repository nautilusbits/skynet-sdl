#pragma once

// The display mode with its queue's latency, and the modes the window's
// swapchain takes.

#include <vector>

#include "retroeng/render/renderer.h"

namespace skynet::app {

/// The VSync modes the window's swapchain takes, tried on main before the
/// loop: each set and read back (the renderer falls back OFF -> ADAPTIVE ->
/// ON). ON always; Android's Vulkan drivers often take nothing else.
std::vector<retroeng::render::VSync> probe_vsync(
    retroeng::render::Renderer& renderer);

/// The mode `wanted` runs in on a swapchain that takes `supported`.
retroeng::render::VSync vsync_in_effect(
    retroeng::render::VSync wanted,
    const std::vector<retroeng::render::VSync>& supported);

// G7 (36ee8f58, #51): the display mode and the queue that goes with it: a mode
// that never waits for the refresh renders flat out anyway, so it shows the
// newest frame (one in flight, older dropped) at no extra cost; VSync on keeps
// every frame for even pacing. The latency follows the mode in effect: OFF
// that falls back to ON (Android) waits for the refresh and keeps the queue.
void set_vsync(retroeng::render::Renderer& renderer,
               retroeng::render::VSync mode,
               const std::vector<retroeng::render::VSync>& supported);

}  // namespace skynet::app
