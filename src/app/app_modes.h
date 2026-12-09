#pragma once

// The app's modes (SkyNet.App/TitleMode.cs, PlayMode.cs, DeathmatchMode.cs):
// the title and the menus off it, a campaign's play, and the network
// deathmatch (the chat line's keys, the soldier's withheld while the menus,
// the console, the chat or the server hold them).

#include <memory>

namespace skynet::app {

class AppMode;

/// The title and the menus off it: no map yet, or a menu that is not the
/// game's. Nothing ticks; the frame draws the menus over the map left behind.
std::unique_ptr<AppMode> make_title_mode();

/// A campaign's play: the soldier, the map, the mission. The session's ticks
/// under the world and the HUD.
std::unique_ptr<AppMode> make_play_mode();

/// A network deathmatch (or a network demo playing): the chat line's and the
/// demo camera's keys, the session's ticks with the soldier's keys withheld
/// while the menus, the console, the chat or the server hold them.
std::unique_ptr<AppMode> make_deathmatch_mode();

}  // namespace skynet::app
