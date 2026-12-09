#pragma once

// Port of SkyNet.Game/DevTools/SessionCommands.cs: the console's commands on a
// GameSession - maps and missions, where the soldier is, the cheats (DOS's
// CHEAT.PRS codes as other names: the codes DOS took after Alt+\ work as typed),
// the kit and the robots. The session is asked for on every command (a new game
// replaces it).
//
//   registry ──► SessionCommands ──► session(): player, soldier, inventory,
//                                    robots, mission table

#include <functional>
#include <string>
#include <vector>

#include "retroeng/core/command_registry.h"

namespace skynet::campaign {
class GameSession;
}

namespace skynet::campaign {

class SessionCommands {
public:
    static constexpr const char* not_in_map = "Not in a map";
    /// The whoami cheat's line (SKYNET.EXE v1.01 0x142892, the literal at
    /// 0x6177e).
    static constexpr const char* who_am_i = "You are #N.";
    /// The clearautomap cheat's line, DOS's typo kept (v1.01 0x1429cc, the
    /// literal at 0x612d1).
    static constexpr const char* automap_cleared = "Automap cleaered.";

    /// Registers the commands; `session` answers the running session, `started`
    /// is called after a command started a map or mission (the app closes its
    /// menus and resumes play).
    static void register_commands(
        retroeng::commands::CommandRegistry& registry,
        std::function<campaign::GameSession&()> session,
        std::function<void()> started = {});

    /// The MAP.NNN numbers in the map archive and the ones the mods add,
    /// ascending.
    static std::vector<int> map_numbers(campaign::GameSession& session);
};

}  // namespace skynet::campaign
