#pragma once

// Port of SkyNet.App/AppMode.cs: what the app is doing in its window — the
// title and its menus, a campaign's play, a network deathmatch (an editor
// later). AppHost owns the window, the renderer, the sound, the console and the
// menus, and hands each frame's input, ticks and draw to the mode of the moment.
//
// A dedicated server is no mode of the window: it runs headless before any of
// this (DmDedicatedRunner in main.cpp).

#include "retroeng/core/loop.h"

namespace skynet::app {

class AppHost;

class AppMode {
public:
    virtual ~AppMode() = default;

    /// The mode's name (diagnostics).
    virtual const char* name() const = 0;

    /// Once a frame, after the shared keys (the menu script, F11 / F12, the
    /// console) and before the ticks: the mode's own keys, or the open menu fed
    /// this frame's input. `seconds` is the frame's length.
    virtual void pump(AppHost& host, float seconds) = 0;

    /// One fixed tick (AppTools::ticks_per_second a second).
    virtual void tick(AppHost& host, const retroeng::TickInput& input,
                      int tick) = 0;

    /// One frame drawn and presented, `alpha` of the way to the next tick.
    virtual void render(AppHost& host, float alpha) = 0;
};

}  // namespace skynet::app
