#pragma once

// The network events on the top-left status lines, as SKYNET.EXE v1.01 prints
// them, and the names in them.

#include <cstdint>
#include <functional>
#include <map>
#include <random>
#include <string>
#include <string_view>
#include <vector>

#include "net/dm_link.h"
#include "net/dm_state.h"

namespace skynet::campaign {
class GameSession;
}

namespace skynet::net {

class DmNetLines {
public:
    /// The session and the link must outlive it.
    DmNetLines(const campaign::GameSession& session, const DmLink& link);

    DmNetLines(const DmNetLines&) = delete;
    DmNetLines& operator=(const DmNetLines&) = delete;

    /// A line for the HUD's status line in its palette colour (DOS's network
    /// events are 0x0C).
    std::function<void(const std::string&, std::uint8_t)> status;

    /// The name of player `id`, also of one gone.
    std::string name_of(int id);

    /// A network event: the STRINGS.PRS line (FUN_001442e4 -> FUN_0012daa8, #P
    /// the player concerned, #K the killer) queued in colour 0x0C
    /// (FUN_0012f8f7): NewPlayer 0x1191e0, PlayerLeft 0x118c7c, PlayerRestart
    /// 0x118f74, PlayerDied1-8 / PlayerSuicide1-4 (0x1192c4), LocalDied
    /// 0x132279, LocalSuicide 0x122c72.
    void event(std::string_view key, int player, int killer = 0);

    /// How a player died: by a killer (who may be gone), or alone.
    enum class Death { Killed, Alone };
    /// Another player's death, in one of DOS's wordings.
    void died(Death how, int victim, int killer);

    /// A line of the game's own in the network events' colour.
    void say(const std::string& text);

    /// The vehicles' drivers as first seen: no line for them.
    void note_seats();
    void forget_seats() { seats_.clear(); }
    /// STRINGS.PRS's line when another player boards or leaves a vehicle, as
    /// SKYNET.EXE v1.01 prints it on a peer's update when its avatar turns
    /// into or out of the network jeep / HK (0x118f2a: PlayerInJeep /
    /// PlayerOutJeep / PlayerInHK / PlayerOutHK, #P the player's name, queued
    /// in colour 0x0C on the top-left status lines). The driver gets no line
    /// of his own (0x130c80 prints none). A new round's return to the markers
    /// prints nothing; a seat first seen (the welcome) neither.
    void seat(const DmVehicle& vehicle, DmVehicleEvent why);

private:
    std::string seat_text(std::string_view key, int id);

    const campaign::GameSession& session_;
    const DmLink& link_;
    std::map<int, std::string> names_;
    /// Each vehicle's driver as last seen here (0 none).
    std::map<int, int> seats_;
    /// Picks DOS's PlayerDiedN / PlayerSuicideN line (rand & 7, rand & 3, each
    /// machine its own).
    std::mt19937 rng_;
};

}  // namespace skynet::net
