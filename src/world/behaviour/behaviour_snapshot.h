#pragma once

// Port of SkyNet.Game/Behaviour/BehaviourSnapshot.cs: what a save keeps of one
// map's LevelBehaviour: every record's state, act and link, the hit points
// left, what is spent, hidden or out of the collision, the movers, triggers,
// doorways, wrecks and lights, the path vehicles and the wall switches turned
// to their ON face. Every list is sorted by file offset, so one state always
// gives one snapshot.

#include <vector>

#include "world/behaviour/path_vehicle.h"

namespace skynet::behaviour {

/// One record's live bytes: its state (bit 0 = enabled), act and link.
struct RecordBytes {
    int offset = 0;
    int state = 0;
    int act = 0;
    int link = 0;

    bool operator==(const RecordBytes& other) const {
        return offset == other.offset && state == other.state &&
               act == other.act && link == other.link;
    }
};

/// The hit points left on a record (the C# tuple (Offset, Hp)).
struct HitPointSnapshot {
    int offset = 0;
    float hp = 0.0f;

    bool operator==(const HitPointSnapshot& other) const {
        return offset == other.offset && hp == other.hp;
    }
};

/// A mover's travel so far, its next direction and whether it is under way.
struct MoverSnapshot {
    int offset = 0;
    float progress = 0.0f;
    float dir = 0.0f;
    bool running = false;

    bool operator==(const MoverSnapshot& other) const {
        return offset == other.offset && progress == other.progress &&
               dir == other.dir && running == other.running;
    }
};

/// A trigger's latches.
struct TriggerSnapshot {
    int offset = 0;
    bool latched = false;
    bool edge_done = false;
    bool exit_walked = false;

    bool operator==(const TriggerSnapshot& other) const {
        return offset == other.offset && latched == other.latched &&
               edge_done == other.edge_done &&
               exit_walked == other.exit_walked;
    }
};

/// A TRANSFRM.PRS wreck's stage and its damage counter.
struct WreckSnapshot {
    int offset = 0;
    int stage = 0;
    float accum = 0.0f;

    bool operator==(const WreckSnapshot& other) const {
        return offset == other.offset && stage == other.stage &&
               accum == other.accum;
    }
};

/// A light's enable word, intensity and flicker phase.
struct LightSnapshot {
    int offset = 0;
    int enable = 0;
    int intensity = 0;
    bool fx_showing = false;
    bool fx_on = false;
    bool announced = false;

    bool operator==(const LightSnapshot& other) const {
        return offset == other.offset && enable == other.enable &&
               intensity == other.intensity && fx_showing == other.fx_showing &&
               fx_on == other.fx_on && announced == other.announced;
    }
};

/// A doorway's touch latch (the C# tuple (Offset, Touching)).
struct DoorwaySnapshot {
    int offset = 0;
    bool touching = false;

    bool operator==(const DoorwaySnapshot& other) const {
        return offset == other.offset && touching == other.touching;
    }
};

struct BehaviourSnapshot {
    std::vector<RecordBytes> records;
    std::vector<HitPointSnapshot> hit_points;
    std::vector<int> spent;
    std::vector<int> cue_spent;
    std::vector<int> hidden;
    std::vector<int> no_collide;
    std::vector<MoverSnapshot> movers;
    std::vector<TriggerSnapshot> triggers;
    std::vector<DoorwaySnapshot> doorways;
    std::vector<WreckSnapshot> wrecks;
    std::vector<LightSnapshot> lights;
    float light_clock = 0.0f;
    std::vector<behaviour::PathVehicleSnapshot> paths;
    std::vector<int> turned;

    bool operator==(const BehaviourSnapshot& other) const {
        return records == other.records && hit_points == other.hit_points &&
               spent == other.spent && cue_spent == other.cue_spent &&
               hidden == other.hidden && no_collide == other.no_collide &&
               movers == other.movers && triggers == other.triggers &&
               doorways == other.doorways && wrecks == other.wrecks &&
               lights == other.lights && light_clock == other.light_clock &&
               paths == other.paths && turned == other.turned;
    }
    bool operator!=(const BehaviourSnapshot& other) const {
        return !(*this == other);
    }
};

}  // namespace skynet::behaviour
