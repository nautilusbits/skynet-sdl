#pragma once

// Port of SkyNet.Game/DevTools/ObjectivePointer.cs: the debug overlay's pointer
// (the Godot port's debug_overlay.gd, read from the live behaviour instead of
// its trigger graph): while the counter is not spent, the records that raise
// an objective act - any of [M1]..[M5], since each takes one off the counter
// whether its section has an entry left or not. An objective record (acts
// 0x26..0x2A, not yet spent) is reached by the chain heads whose links walk
// to it: a trigger, a breakable or the chain's first record (else the record
// itself, marked unsure); a robot
// carrying such an act (its start marker's act, run when it dies) is a source
// too. The nearest live source on this map gets the pointer. With none here,
// the mission's other maps (the same decade) are searched along the doorways,
// breadth first, in their authored state, and this map's doorway that leads
// there gets the pointer. Nothing here changes the game; the other maps'
// records are kept until the session changes.
//
//   pending [M2] <- objective @1a2b3 act 27 <- link <- trigger @1a000 (head)
//   robots: DeathAct 0x27, DeathState bit 2, alive
//   none on the map -> its doorways -> ... -> a map with a source -> this
//   map's doorway to it

#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "retroeng/core/math.h"
#include "formats/map_file.h"
#include "world/behaviour/level_behaviour.h"
#include "world/behaviour/mission_progress.h"
#include "ui/devtools/game_lines.h"

namespace skynet::campaign {
class GameSession;
}

namespace skynet::devtools {

class ObjectivePointer {
public:
    /// The overlay's cut of an entry's text.
    static constexpr int text_width = 90;

    /// The report for the session as it stands (ObjectiveReport::none()
    /// without a mission).
    ObjectiveReport find(campaign::GameSession& session);

    /// The sections [M1]..[M5] (0-based) whose next entry is still to come;
    /// with no briefing text, every section while the counter is not spent.
    static std::vector<int> pending_sections(
        const campaign::GameSession& session);
    /// Every section [M1]..[M5] (0-based).
    static std::vector<int> all_sections();

    /// A record as the pointer names it: its mesh name, marker or sprite
    /// (bank/record), offset, act and kind.
    static std::string describe(const formats::MapFile& map,
                                const behaviour::LevelBehaviour& behaviour,
                                const formats::MapEntity& e);

    /// A sprite by its texture bank and record ("sprite 214/3"), as the Godot
    /// overlay names it.
    static std::string sprite_label(const formats::MapEntity& e);

private:
    struct Opened {
        std::unique_ptr<formats::MapFile> map;
        std::unique_ptr<behaviour::MissionProgress> mission;
        std::unique_ptr<behaviour::LevelBehaviour> behaviour;
    };

    struct Source {
        retroeng::Vec3 at;
        std::string text;
        bool unsure = false;
    };

    struct Elsewhere {
        std::optional<retroeng::devtools::OverlayTarget> target;
        std::optional<std::string> note;
    };

    /// Another map's records and rules as authored (kept for the session).
    std::optional<std::pair<const formats::MapFile*,
                            const behaviour::LevelBehaviour*>>
    open(campaign::GameSession& session, int number);

    /// Breadth first along the doorways through the mission's maps (the
    /// decade of this one): the first map with a source, and this map's
    /// doorway towards it.
    Elsewhere elsewhere(campaign::GameSession& session,
                        const formats::MapFile& map,
                        const behaviour::LevelBehaviour& behaviour,
                        const std::vector<int>& pending,
                        const retroeng::Vec3& feet);

    /// The objective records of `map` for the pending sections and the chain
    /// heads that reach them.
    static void records(const formats::MapFile& map,
                        const behaviour::LevelBehaviour& behaviour,
                        const std::vector<int>& pending,
                        std::vector<Source>& into);
    /// The robots of another map whose start marker hands them a pending act.
    static void robots(const formats::MapFile& map,
                       const std::vector<int>& pending,
                       std::vector<Source>& into);
    static std::optional<retroeng::devtools::OverlayTarget> nearest(
        const std::vector<Source>& sources,
                                                  const retroeng::Vec3& feet);
    static std::string entry(const campaign::GameSession& session,
                             int section);
    static std::string join_note(const std::string& a, const std::string& b);

    const campaign::GameSession* session_ = nullptr;
    std::map<int, std::unique_ptr<Opened>> maps_;
};

}  // namespace skynet::devtools
