// Port of SkyNet.Game/Menu/MenuSystem.cs's open*() calls: the title menu, the
// HI-RES TEXTURES notice, the in-game Esc menu, the mission screen, the network
// screens over the title and the RESTART MISSION? box. They live apart from
// menu_system.cpp so that file need not know every screen.

#include "ui/menu/menu_system.h"

#include "ui/menu/data_notice.h"
#include "ui/menu/mission_screen.h"
#include "ui/menu/mods_screen.h"
#include "ui/menu/net_screens.h"
#include "ui/menu/screens.h"

namespace skynet::menu {

void MenuSystem::open_title() {
    in_game_ = false;
    replace(new MainMenuScreen());
    offer_hires_notice();
    offer_data_notice();
}

// UNKNOWN GAME DATA over the top screen, the first time the title opens;
// IGNORE keeps its key in the settings (saved by the notice's change).
void MenuSystem::offer_data_notice() {
    if (data_noticed_ || context_.unknown_data.empty() ||
        settings_.ignored_data == DataNotice::key(context_.unknown_data)) {
        return;
    }

    data_noticed_ = true;
    push(new DataNotice(context_.unknown_data, [this](const std::string& key) {
        settings_.ignored_data = key;
    }));
}

void MenuSystem::offer_hires_notice() {
    if (dynamic_cast<HiresNotice*>(current()) == nullptr &&
        HiresNotice::due(settings_, context_)) {
        push(new HiresNotice());
    }
}

void MenuSystem::open_pause() {
    in_game_ = true;
    replace(new MainMenuScreen());
}

MissionScreen& MenuSystem::open_mission(const MissionBriefing& briefing) {
    // The briefing's movie plays by itself on the mission's first briefing
    // only (a restart's, a reload's: the BRIEFING tab still plays it);
    // another mission plays its own again.
    const std::pair<formats::GameKind, int> key{briefing.game,
                                                briefing.mission};
    const bool first = briefing.movie.has_value() && briefed_ != key;
    if (first) {
        briefed_ = key;
    }

    in_game_ = true;
    MissionScreen* screen = new MissionScreen(briefing);
    screen->auto_play = first;
    replace(screen);
    return *screen;
}

void MenuSystem::open_network(bool join) {
    in_game_ = false;
    replace(new MainMenuScreen());
    push(new NewGameScreen());
    push(new MultiplayerScreen());
    push(join ? static_cast<MenuScreen*>(new NetJoinScreen())
              : static_cast<MenuScreen*>(new NetHostScreen()));
}

void MenuSystem::open_restart() {
    in_game_ = true;
    replace(ConfirmBox::restart());
}

}  // namespace skynet::menu
