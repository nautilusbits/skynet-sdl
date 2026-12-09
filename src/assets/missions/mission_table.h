#pragma once

// Port of SkyNet.Game/Campaign/MissionTable.cs: the campaign's mission rows
// (SKYNET.EXE v1.01's table at 0x34846, Future Shock's at 0x341ce, 0x5C bytes
// a row; docs/game-logic/objectives.md). A row is the mission's number, the
// map it starts on (every other map is reached through 0xF0 doorways) and the
// mode it is played in.

#include <optional>
#include <string>
#include <vector>

#include "formats/game_data.h"

namespace skynet::missions {

/// How the player moves on a mission (mission table +0x08: 0 foot, 4 jeep, 8
/// HK).
enum class PlayerMode { Foot = 0, Jeep = 4, Hk = 8 };

/// One row of the mission table.
struct Mission {
    int number = 0;
    int start_map = 0;
    PlayerMode mode = PlayerMode::Foot;
    /// The movie the BRIEFING tab plays (row +0x1B, "gamedata\seqNN.vid");
    /// nullopt: none.
    std::optional<std::string> briefing_movie{};
    /// The movie after the mission is won, before the next (row +0x43);
    /// nullopt: none.
    std::optional<std::string> win_movie{};
};

inline bool operator==(const Mission& a, const Mission& b) {
    return a.number == b.number && a.start_map == b.start_map &&
           a.mode == b.mode && a.briefing_movie == b.briefing_movie &&
           a.win_movie == b.win_movie;
}
inline bool operator!=(const Mission& a, const Mission& b) { return !(a == b); }

class MissionTable {
public:
    /// SkyNET's eight missions.
    static const MissionTable& sky_net();
    /// Future Shock's nineteen.
    static const MissionTable& future_shock();
    /// `game`'s table (Future Shock's, else SkyNET's).
    static const MissionTable& for_game(formats::GameKind game);

    /// `game`'s table with the mods' added missions after it
    /// (ModMissions::for_game); a fresh table, since the mods come and go.
    static MissionTable playable(formats::GameKind game);

    explicit MissionTable(std::vector<Mission> missions);

    const std::vector<Mission>& missions() const noexcept { return missions_; }

    /// The mission numbered `number`; nullopt when the table has none.
    std::optional<Mission> by_number(int number) const;
    /// The mission's row in the table (DOS's statistics row index), -1 when
    /// not in it.
    int index_of(const Mission& mission) const;
    /// The mission that starts on `map`; nullopt when it starts none.
    std::optional<Mission> starting_on(int map) const;
    /// The mission a loose map is played in when nothing runs yet: the one
    /// starting on it, else the one whose start map shares its decade
    /// (MAP.214 -> mission 1, MAP.250 -> mission 5). A side area reached
    /// during a mission stays in that mission (the caller's rule).
    std::optional<Mission> for_map(int map) const;
    /// The mission after `mission` in table order; nullopt at the campaign's
    /// end.
    std::optional<Mission> after(const Mission& mission) const;

private:
    std::vector<Mission> missions_;
};

}  // namespace skynet::missions
