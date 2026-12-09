#pragma once

// Port of SkyNet.Game/Campaign/PlayScript.cs: a scripted play of a GameSession
// (--play-script, tests): the soldier is put where a step needs him, with real
// collision, and the use key and the crosshair go through the session's tick as
// a player's would. One step per line, '#' comments; record ids are MAP file
// offsets (hex with 0x), the ids of the Godot port's mission specs.
//
//   mission N            start mission N of the table (its briefing, its first map)
//   map N                start on MAP.N (the mission of its decade)
//   use 0xOFF            stand by the record, face it, press the use key for one tick, then 0.5 s
//   stand 0xOFF          stand on the record (a walk-on pad, a lift) for 1 s
//   goto x,y,z [yaw]     put the feet there (level axes) and settle 0.5 s
//   look YAW [PITCH]     turns the view (degrees), no tick (a screenshot's framing)
//   noclip on|off        the soldier flies and passes through walls (a screenshot's framing)
//   shoot 0xOFF N        N points of weapon damage on the record, through the weapons' targets
//   wait S               S seconds with no input
//   god on|off           the soldier takes no damage (on by default: a script plays the
//                        route, the robots shoot back); off lets a script test death
//   hurt N               N points through the armour, no tick (a screenshot of the red flash)
//   robots               lists the map's robots (name, feet, alive) in the log
//   meet NAME [D]        stands the feet D (default 400) in front of the nearest live robot
//                        whose name holds NAME, facing it, and settles 0.5 s
//   expect map|mission|left|phase|alive V    a check; a failed one is reported and the run goes on
//   until map|mission|left|phase|alive V S   plays up to S seconds until the check holds (a check)

#include <functional>
#include <string>
#include <vector>

namespace skynet::campaign {

class GameSession;

class PlayScript {
public:
    static PlayScript parse(const std::vector<std::string>& lines);
    static PlayScript load(const std::string& path);

    int steps() const { return static_cast<int>(steps_.size()); }

    /// Plays the script; returns the failed checks (empty: every check held).
    std::vector<std::string> run(
        GameSession& session,
        const std::function<void(const std::string&)>& log = {}) const;

private:
    struct Step {
        int line = 0;
        std::vector<std::string> words;
    };

    std::vector<Step> steps_;
};

}  // namespace skynet::campaign
