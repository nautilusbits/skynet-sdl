// SkyNet.App/TitleMode.cs, PlayMode.cs and DeathmatchMode.cs: the title
// (frozen, the frame draws the menus), a campaign's play (the session's
// ticks) and the network deathmatch (its own keys, the soldier's withheld
// while the menus, the console, the chat or the server hold them). All hand
// the frame back to AppHost::draw_frame.

#include "app/app_modes.h"

#include <memory>

#include "retroeng/core/dev_console.h"
#include "retroeng/core/loop.h"

#include "app/app_host.h"
#include "ui/menu/menu_system.h"
#include "app/app_mode.h"
#include "net/dm_game.h"

namespace skynet::app {
namespace {

/// The title and the menus off it: the host's Frozen always holds, so no tick
/// changes the game; the frame still draws what is left behind the menu.
class TitleMode final : public AppMode {
public:
    const char* name() const override { return "title"; }

    void pump(AppHost& host, float seconds) override {
        host.silence_engine_when_frozen();
        host.game_keys_or_menu(seconds);
    }

    void tick(AppHost&, const retroeng::TickInput&, int) override {
        // Frozen: no map, or a menu that is not the game's.
    }

    void render(AppHost& host, float alpha) override {
        host.draw_frame(alpha);
    }
};

/// A campaign's play: the game's keys with the menus shut, the session's
/// ticks, the world under the HUD.
class PlayMode final : public AppMode {
public:
    const char* name() const override { return "play"; }

    void pump(AppHost& host, float seconds) override {
        host.silence_engine_when_frozen();
        host.game_keys_or_menu(seconds);
    }

    void tick(AppHost& host, const retroeng::TickInput& input,
              int number) override {
        (void)number;
        host.simulate(input);
    }

    void render(AppHost& host, float alpha) override {
        host.draw_frame(alpha);
    }
};

/// A network deathmatch (or a network demo playing). The chat line and the
/// demo camera take the frame's keys first; the game's keys and the menus
/// follow. The session ticks under the menus, the console and the chat (no
/// local pause in a network game), but the soldier's keys are withheld then.
class DeathmatchMode final : public AppMode {
public:
    const char* name() const override { return "deathmatch"; }

    void pump(AppHost& host, float seconds) override {
        host.silence_engine_when_frozen();
        if (!host.menu().is_open() && host.has_level() && host.net_keys()) {
            return;
        }

        host.game_keys_or_menu(seconds);
    }

    void tick(AppHost& host, const retroeng::TickInput& input,
              int number) override {
        (void)number;
        net::DmGame* dm = host.dm();
        if (host.frozen() || dm == nullptr) {
            return;
        }

        // The soldier gets no keys under the menus, the console, while the
        // chat line is typed, before the server's spawn or after the round.
        const bool held = host.menu().is_open() || host.console().is_open() ||
                          dm->input_blocked();
        host.simulate(held ? retroeng::TickInput{} : input,
                      dm->replay() != nullptr);
    }

    void render(AppHost& host, float alpha) override {
        host.draw_frame(alpha);
    }
};

}  // namespace

std::unique_ptr<AppMode> make_title_mode() {
    return std::make_unique<TitleMode>();
}

std::unique_ptr<AppMode> make_play_mode() {
    return std::make_unique<PlayMode>();
}

std::unique_ptr<AppMode> make_deathmatch_mode() {
    return std::make_unique<DeathmatchMode>();
}

}  // namespace skynet::app
