#pragma once

// What a campaign session asks its presenter (the app) to show.

#include <cstdint>
#include <string>

#include "assets/missions/mission_table.h"

namespace skynet::formats {
class Briefing;
}

namespace skynet::campaign {

class GameSession;

/// What the session asks its presenter (the app) to show. Every method has an
/// empty default.
class SessionListener {
public:
    virtual ~SessionListener() = default;

    /// A map was entered: build its picture (GameSession::map_file(),
    /// GameSession::behaviour()).
    virtual void map_entered(GameSession& session) { (void)session; }
    /// A mission (re)starts on its first map: its briefing, when it has one.
    virtual void mission_started(const missions::Mission& mission,
                                 const formats::Briefing* briefing,
                                 bool restart) {
        (void)mission;
        (void)briefing;
        (void)restart;
    }
    virtual void hint(const std::string& text) { (void)text; }
    /// An objective's line (DOS prints it only when longer than 2 characters;
    /// sound 0x51 either way).
    virtual void objective(const std::string& text) { (void)text; }
    /// The top-left status line (pickups, MISSION COMPLETE ...).
    virtual void status(const std::string& text) { (void)text; }
    /// The same in palette index `colour` (the night moon's "OW!" is 8).
    virtual void status(const std::string& text, std::uint8_t colour) {
        (void)colour;
        status(text);
    }
    virtual void mission_complete(const missions::Mission& mission) { (void)mission; }
    virtual void mission_failed(const missions::Mission& mission, bool died) {
        (void)mission;
        (void)died;
    }
    /// The MISSION FAILED banner has stood its failed_hold and auto_restart is
    /// off: the session holds at SessionPhase::Failed until restart_mission()
    /// (the app asks RESTART MISSION?). Null: a loose map.
    virtual void restart_offered(const missions::Mission* mission) { (void)mission; }
    virtual void campaign_complete() {}
};

}  // namespace skynet::campaign
