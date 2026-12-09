#pragma once

// The console in a deathmatch: its own commands, and the ones it refuses.

#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace retroeng::commands {
class CommandRegistry;
}

namespace skynet::campaign {
class GameSession;
}

namespace skynet::net {

class DmGame;

class DmCommands {
public:
    /// Both must outlive it.
    DmCommands(DmGame& game, campaign::GameSession& session)
        : game_(game), session_(session) {}
    ~DmCommands();
    DmCommands(const DmCommands&) = delete;
    DmCommands& operator=(const DmCommands&) = delete;

    /// Commands that would leave the arena or change the session under the
    /// wire (the Godot port's NET_REFUSED, its session-changing part).
    static const std::vector<std::string>& refused();

    /// The cheats (the Godot port's NET_REFUSED, its cheat part; DOS skips its
    /// flagged CHEAT.PRS codes in a network game, FUN_00142658: god, every
    /// weapon, the super UZI, ammo, health and armour...): refused in a network
    /// game unless the host allowed them (DmSettings::cheats).
    static const std::vector<std::string>& cheats();

    /// The deathmatch's console commands (DmGame.cs's Register): `players`,
    /// `face`, `class`, `say`, `newround`, `scores`, `level`,
    /// `vehicles` and `pickups`.
    void add(retroeng::commands::CommandRegistry& commands);
    /// Takes them out of the registry again.
    void remove();

    /// Wraps the commands that leave the arena or change the session (and the
    /// cheats) so they refuse while `active()` and cheats are not allowed
    /// (DmGame.cs's Guard). Called once, the game started or not. While
    /// `active()` holds they refuse, as the Godot port's console does in a
    /// network game; the cheats too while `cheats_allowed()` does not hold (the
    /// host's --cheats or the menu's CHEATS; the scripted runs pass the flag).
    static void guard(retroeng::commands::CommandRegistry& commands,
                      std::function<bool()> active,
                      std::function<bool()> cheats_allowed = nullptr);

private:
    void add_player_commands();
    void add_round_commands();
    void add_arena_commands();

    std::string players() const;
    std::string face(int id);
    std::string level() const;
    std::string vehicles() const;
    std::string pickups() const;
    std::string navmesh(const std::optional<std::string>& word);
    /// The id of the nearest living body to the soldier, one with no wall
    /// between first; INT_MIN: none.
    int nearest() const;

    DmGame& game_;
    campaign::GameSession& session_;
    /// The registry outlives the game the commands point at.
    retroeng::commands::CommandRegistry* registry_ = nullptr;
};

}  // namespace skynet::net
