#pragma once

// Play > Preview's Inspect labels: what the overlay writes next to things in
// the view, read from the running session. A label is a kind, a world point
// and its lines; the drawing (InspectWindow) projects it and knows nothing of
// the game.
//
//   Enemy --facts()--> RobotFacts --robot_lines()--> InspectLabel
//   map + LevelBehaviour --index()--> RecordIndex (once per map)
//        --facts(entry, level)--> DestructibleFacts / TriggerFacts
//        --destructible_lines() / trigger_lines()--> InspectLabel
//
//   T800 #12 walker               CRATE  @73120  0x18 destructible (stage)
//   hp 120/300  dmg 25            hp 40/100  stage 2/3
//   active  ai Combat, sees       intact
//   AIS pc 12A5F0 anim 12B010     drops MEDKIT|nothing  blast 200
//   1234 u                        sets off DOOR  @74000  0x3F slide X +64
//                                 1234 u
//
//   GATE  @74213  0xEF use gate
//   use  armed
//   starts 3: DOOR  @74000  0x3F slide X +64
//   1234 u                        (and a line along the chain it starts)
//
// Far from the soldier a label is one line, so a crowd stays readable:
//
//   t800  hp 120/300    CRATE  @73120 ...  hp 40/100    GATE ...  armed

#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "retroeng/core/math.h"
#include "gameplay/enemies/robot_ai.h"

namespace skynet::behaviour {
class LevelBehaviour;
}
namespace skynet::campaign {
class DestructionTable;
struct PickupItem;
}
namespace skynet::enemies {
class Enemy;
}
namespace skynet::formats {
class MapFile;
}
namespace skynet::weapons {
class WeaponTable;
}

namespace skynet::editor {

/// What a label stands for (its colour, its toggle).
enum class LabelKind {
    Robot,
    /// The F12 overlay's pointer: the next objective's source.
    Objective,
    Destructible,
    /// A record the player sets off, with its chain.
    Trigger,
};

/// How much a label says: all its lines, or one (name and state) far off.
enum class LabelDetail {
    Full,
    Short,
};

/// How a label is drawn: a dead robot's or a spent record's greyed.
enum class LabelTone {
    Live,
    Dead,
    Spent,
};

struct InspectLabel {
    LabelKind kind = LabelKind::Robot;
    LabelTone tone = LabelTone::Live;
    retroeng::Vec3 at;
    std::vector<std::string> lines;
    /// From the soldier's feet, world units.
    float distance = 0.0f;
    /// A trigger's chain: the points of the records it starts, in order; a
    /// line runs from `at` through them.
    std::vector<retroeng::Vec3> links;
};

/// A robot's place in the run: on the map, waiting (hidden: a spawn or a
/// dormant trap not yet out) or dead.
enum class RobotLife {
    Active,
    Waiting,
    Dead,
};

/// What a robot's label says, read from the robot.
struct RobotFacts {
    std::string name;
    int type = 0;
    /// The AI state id (7 walker, ...).
    int state = 0;
    float hp = 0.0f;
    float max_hp = 0.0f;
    /// One shot's damage to the soldier per firing segment (the difficulty
    /// applied); empty: it never fires.
    std::vector<int> damage;
    RobotLife life = RobotLife::Active;
    /// IMPROVED: its alertness ("Combat"); CLASSIC: its alert bit ("alerted",
    /// "calm").
    std::string alert;
    bool sees = false;
    /// The AIS script: no brain, or the next op's VA (0: ended), the
    /// animation block's VA and the WAIT left.
    bool scripted = false;
    std::uint32_t pc = 0;
    std::uint32_t anim = 0;
    float wait = 0.0f;
    float distance = 0.0f;
};

/// What facts() reads besides the robot.
struct RobotScene {
    enemies::RobotAi ai = enemies::RobotAi::Classic;
    const weapons::WeaponTable* weapons = nullptr;
    /// The difficulty's damage to the soldier.
    float damage_scale = 1.0f;
    retroeng::Vec3 feet;
};

/// A record's place in the run: still to break or fire, or spent.
enum class RecordLife {
    Live,
    Spent,
};

/// A map's records that get labels, found once per map: what does not
/// change while it runs.
struct RecordIndex {
    struct Destructible {
        int key = 0;
        retroeng::Vec3 at;
        /// TriggerChains::label: name, key and act.
        std::string name;
        /// A hit-point pool (else a wreck stepped by hits or a chain).
        bool pooled = false;
        float max_hp = 0.0f;
        /// TRANSFRM.PRS stages (0: none).
        int stages = 0;
        /// drop_names() of its destruction type.
        std::vector<std::string> drops;
        /// Its radial blast's strength (the link record's i16; 0 none).
        int blast = 0;
        /// The record a hit or its death sets off (label); "" none.
        std::string sets_off;
    };
    struct Trigger {
        int key = 0;
        retroeng::Vec3 at;
        std::string name;
        /// TriggerFire::mode: walk, use, prox, exit, shot_each, shot_death,
        /// counter.
        std::string mode;
        /// The points of the records its chain starts, in order.
        std::vector<retroeng::Vec3> path;
        /// The first of them (label); "" none.
        std::string first;
    };

    std::vector<Destructible> destructibles;
    std::vector<Trigger> triggers;
};

/// What a destructible's label says.
struct DestructibleFacts {
    std::string name;
    bool pooled = false;
    float hp = 0.0f;
    float max_hp = 0.0f;
    /// 0-based, of `stages` (0: no stages).
    int stage = 0;
    int stages = 0;
    RecordLife life = RecordLife::Live;
    std::vector<std::string> drops;
    int blast = 0;
    std::string sets_off;
    float distance = 0.0f;
};

/// What a trigger's label says.
struct TriggerFacts {
    std::string name;
    std::string mode;
    /// Live: armed (TriggerFire::armed); Spent: nothing more to set off.
    RecordLife life = RecordLife::Live;
    int starts = 0;
    std::string first;
    float distance = 0.0f;
};

class InspectLabels {
public:
    static RobotFacts facts(const enemies::Enemy& robot,
                            const RobotScene& scene);

    /// Labels farther than this from the soldier are one line (units).
    static constexpr float full_distance = 1000.0f;
    /// The detail of a label `distance` units from the soldier.
    static LabelDetail detail_at(float distance);

    /// The label's lines, as the sketch above.
    static std::vector<std::string> robot_lines(
        const RobotFacts& f, LabelDetail detail = LabelDetail::Full);

    static const char* life_word(RobotLife life);

    /// The destructibles (a pool of hit points, TRANSFRM.PRS stages or a
    /// demolish act) and the triggers (records the player sets off that
    /// start a chain, and doorways) of `map`, run by `level`.
    static RecordIndex index(const formats::MapFile& map,
                             const behaviour::LevelBehaviour& level,
                             const campaign::DestructionTable& destruction,
                             const std::map<int, campaign::PickupItem>& items);

    /// What destruction type `destroy_type` may drop, each choice once: the
    /// item's name ("MEDKIT"), "sprite 214/3" for scenery, "nothing"; empty
    /// when it has no drop list.
    static std::vector<std::string> drop_names(
        int destroy_type, const campaign::DestructionTable& destruction,
        const std::map<int, campaign::PickupItem>& items);

    static DestructibleFacts facts(const RecordIndex::Destructible& entry,
                                   const behaviour::LevelBehaviour& level,
                                   const retroeng::Vec3& feet);
    static TriggerFacts facts(const RecordIndex::Trigger& entry,
                              const behaviour::LevelBehaviour& level,
                              const retroeng::Vec3& feet);

    static std::vector<std::string> destructible_lines(
        const DestructibleFacts& f, LabelDetail detail = LabelDetail::Full);
    static std::vector<std::string> trigger_lines(
        const TriggerFacts& f, LabelDetail detail = LabelDetail::Full);
};

}  // namespace skynet::editor
