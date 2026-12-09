#pragma once

// Port of SkyNet.Game/Campaign/CampaignControls.cs: the game's actions (their
// ids are the TickInput bits) and what one tick's input does to a GameSession:
// the end screen skipped, noclip toggled, the weapon keys read, the session
// ticked. The app's loop, the demo player and the tests all go through tick(),
// so a recorded input replays the very tick the player had.

#include <array>
#include <functional>
#include <string>
#include <tuple>
#include <vector>

#include "retroeng/core/loop.h"
#include "retroeng/platform/action_set.h"
#include "gameplay/automap/automap_camera.h"
#include "gameplay/campaign/game_session.h"
#include "gameplay/player/player_controller.h"
#include "gameplay/weapons/weapon_system.h"

namespace skynet::campaign {

class CampaignControls {
public:
    /// The game's actions, registered in their fixed order.
    static CampaignControls create();

    /// The game's actions, registered in their fixed order.
    retroeng::platform::ActionSet actions;

    int forward = -1;
    int back = -1;
    int left = -1;
    int right = -1;
    int run = -1;
    int jump = -1;
    int crouch = -1;
    int turn_left = -1;
    int turn_right = -1;
    int look_up = -1;
    int look_down = -1;
    int slide = -1;
    int use = -1;
    int fire = -1;
    /// C# `Throw` (the member cannot be spelled `throw`).
    int throw_item = -1;
    /// Keys 1-7, one per Inventory::key_groups row.
    std::array<int, std::tuple_size<decltype(
                        weapons::Inventory::key_groups)>::value>
        weapon_keys{};
    int previous_weapon = -1;
    int next_weapon = -1;
    std::array<int, 5> thrown_keys{};
    int noclip = -1;
    int quick_save = -1;
    int quick_load = -1;
    int confirm = -1;
    int pause = -1;
    /// The automap (CONTROLS slot 17, DOS's Tab).
    int automap = -1;
    /// The automap's turn, tilt and zoom actions (the d-pad and the shoulders
    /// on a pad).
    struct AutomapMoves {
        int turn_left = -1;
        int turn_right = -1;
        int tilt_up = -1;
        int tilt_down = -1;
        int zoom_in = -1;
        int zoom_out = -1;
    };
    AutomapMoves automap_moves;
    /// The next owned, non-empty thrown item (the touch screen's ITEM button).
    int next_thrown = -1;

    player::PlayerActions player;

    /// The actions' names by id (a demo's header).
    std::vector<std::string> names() const;

    /// The automap's keys held, by `is_down` of an action.
    automap::AutomapKeys automap_held(
        const std::function<bool(int)>& is_down) const;

    /// The weapons' input of a tick. A press counts even when it was let go
    /// before the tick (a quick click in a slow frame, a script's key step), as
    /// DOS's key handler latches it.
    weapons::WeaponInput weapon_input(const retroeng::TickInput& tick) const;

    /// One tick of `session` from `tick` (with `weapons` as
    /// weapon_input(tick) made it, or changed by a scripted run).
    void tick(GameSession& session, const retroeng::TickInput& tick,
              const weapons::WeaponInput& weapons) const;

    /// Whether Fire or Throw is held in `tick`.
    bool triggers_held(const retroeng::TickInput& tick) const;

    /// `tick` without Fire and Throw: the click that closed a menu (BEGIN,
    /// RETURN) is still held as play resumes and must not shoot (#30).
    retroeng::TickInput without_triggers(const retroeng::TickInput& tick) const;
    /// --fire-demo's tick number `played`: `tick` with the trigger held for a
    /// second and a pipe bomb thrown.
    retroeng::TickInput with_fire_demo(const retroeng::TickInput& tick,
                                       int played) const;

    /// One tick from the input alone.
    void tick(GameSession& session, const retroeng::TickInput& tick) const;

private:
    CampaignControls();
};

}  // namespace skynet::campaign
