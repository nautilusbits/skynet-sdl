#pragma once

// Port of SkyNet.Game/Enemies/PathVehicle.cs: a machine that drives a path of
// markers, DOS AI state 11, SKYNET.EXE v1.01 handler 0x127400. The cargo truck
// into MAP.210's base, MAP.260's convoy, MAP.280's boss chase and the HK that
// lifts the soldier off MAP.234's roof.
//
// Each tick: pick the path up at the actor marker's own link at that segment's
// speed (speed_k x its length), drive a straight 3D line to the marker (no
// terrain, no collision), turn the yaw toward it at `turn` (visual only), and
// within `reach` take the next marker: a variant-3 marker whose bit 0 is up is
// the new target (type 105 loops back to the head); anything else is the end of
// the path, which is flipped once (ObjFlipLink) and the link to it is cut. A
// path whose marker bit is down brakes and clears the bit down the whole
// chain, so a lever has to switch it on again.
//
// The enable bits and links belong to the level behaviour; PathVehicle holds
// only where the machine is, which marker it drives at and how fast it goes.

#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "retroeng/core/math.h"
#include "retroeng/core/state_hash.h"
#include "formats/map_file.h"

namespace skynet::behaviour {

/// What a save keeps of one path vehicle (PathVehicle::snapshot).
struct PathVehicleSnapshot {
    int id = 0;
    bool started = false;
    retroeng::Vec3 position{};
    float yaw = 0.0f;
    int target = 0;
    float speed = 0.0f;
    float target_speed = 0.0f;
    bool finished = false;
    bool dead = false;

    bool operator==(const PathVehicleSnapshot& other) const {
        return id == other.id && started == other.started &&
               position == other.position && yaw == other.yaw &&
               target == other.target && speed == other.speed &&
               target_speed == other.target_speed &&
               finished == other.finished && dead == other.dead;
    }
};

/// The level behaviour the vehicles drive on: the map, its enable bits
/// (state & 1), its chain links, and the end-of-path event. The runtime
/// LevelBehaviour supplies it.
class PathHost {
public:
    virtual ~PathHost() = default;

    virtual const formats::MapFile& map() const = 0;
    /// The record's state bit 0 (the behaviour table's state; a record that is
    /// not in it is off).
    virtual bool enabled(int offset) const = 0;
    /// The record's chain link (0: none).
    virtual int link(int offset) const = 0;
    /// Clears the enable bit of a record that is in the behaviour table.
    virtual void clear_enable_of(int offset) = 0;
    /// The path ran out at `last`, whose link reaches `end` (a record that is
    /// not a marker): the graph's path@vehicle, the end's chain walked once,
    /// and the link cut.
    virtual void path_ended(int vehicle, int last, int end) = 0;
};

class PathVehicle {
public:
    /// Segment speed = k x its length (u/s): (len*80 + 128) >> 8.
    static constexpr float speed_k = 80.0f / 256.0f;
    /// Speed change, units/s^2.
    static constexpr float accel = 160.0f;
    /// Yaw turn rate: 128/2048 of a turn per second (22.5 degrees/s).
    static constexpr float turn = 128.0f / 2048.0f * 6.28318530717958647692f;
    /// 3D distance that counts as arrived.
    static constexpr float reach = 80.0f;
    static constexpr int max_hops = 64;
    /// Marker type 105: back to the head of the path.
    static constexpr int marker_path_loop = 105;
    /// Robots::marker_lift: the machine's origin sits this far above its
    /// marker's DOS y.
    static constexpr int marker_lift = 0x10;

    /// Builds the machine at an actor marker: its own link is the head of the
    /// path.
    PathVehicle(PathHost& host, const formats::MapEntity& marker);

    /// The actor marker's file offset.
    int id() const { return id_; }
    /// The first marker of the path: the actor marker's own link.
    int head() const { return head_; }
    int vehicle_type() const { return vehicle_type_; }
    /// MAP.260's convoy trucks (marker sub+0xa bit 7): once ticked in the
    /// window they are on the always-active list and tick wherever the player
    /// is, twice while he is near.
    bool convoy() const { return convoy_; }
    bool started() const { return started_; }
    /// Where the machine was built: the actor marker marker_lift down, then
    /// stood by stand_at.
    retroeng::Vec3 spawn() const { return spawn_; }
    retroeng::Vec3 position() const { return position_; }
    /// Radians; 0 faces -Z (DOS +Z).
    float yaw() const { return yaw_; }
    /// The marker being driven at (0: the path has not been picked up yet).
    int target() const { return target_; }
    float speed() const { return speed_; }
    float target_speed() const { return target_speed_; }
    /// The path ran out on a record that is not a marker, which was fired.
    bool finished() const { return finished_; }
    /// The robot was destroyed: the machine no longer drives.
    bool dead() const { return dead_; }
    void set_dead(bool dead) { dead_ = dead; }

    /// Stands on the surface under its marker; a machine that has not picked
    /// its path up yet moves to `at`. The machine is a robot DOS builds
    /// through FUN_0012a4f0 like any other, so FUN_0012a52c stands it on the
    /// surface under its marker (Robots::stand_on_floor: hvytnk and tranenem
    /// 20, bosschss 76; the trucks, sgtcar00 and hk_ftr have no stand height).
    /// Handler 0x127400 then drives the origin straight at each path marker's
    /// own X/Y/Z.
    void stand_at(const retroeng::Vec3& at);

    /// One frame of the engine's actor sweep with the player's feet at
    /// `player`.
    void tick(float dt, const retroeng::Vec3& player);

    /// How many times the engine ticks this machine with the player at
    /// `player`: the grid window, plus the always-active list for a started
    /// convoy actor.
    int ticks_from(const retroeng::Vec3& player) const;
    bool in_window(const retroeng::Vec3& player) const;

    /// How long the machine takes to drive its path from where it stands, in
    /// seconds of its own ticks, every marker taken as on; `cap` stops a loop.
    float drive_seconds(float dt = 1.0f / 60.0f, float cap = 600.0f) const;

    /// Where the machine is on its path (a save).
    PathVehicleSnapshot snapshot() const;
    /// Puts a snapshot back.
    void restore(const PathVehicleSnapshot& s);
    /// The vehicle back at its marker, standing, the path not picked up.
    void reset();

    std::string to_string() const;

private:
    const formats::MapEntity* record(int offset) const;
    static retroeng::Vec3 pos(const formats::MapEntity& e);

    /// Handler 0x127400, one run of it.
    void drive(float dt);
    static float wrap(float a);
    /// The stop case (ObjFlipLink with "and 0xFE"): the whole path goes off.
    void stop_path();

    PathHost* host_ = nullptr;
    int id_ = 0;
    int head_ = 0;
    int vehicle_type_ = 0;
    bool convoy_ = false;
    bool started_ = false;
    retroeng::Vec3 spawn_{};
    retroeng::Vec3 position_{};
    float yaw_ = 0.0f;
    int target_ = 0;
    float speed_ = 0.0f;
    float target_speed_ = 0.0f;
    bool finished_ = false;
    bool dead_ = false;
};

/// The path vehicles of one level, by actor-marker offset. Robots reads their
/// poses for the robots it built at the same markers.
class PathVehicles {
public:
    /// An empty set: the level behaviour fills it once it has classified its
    /// records.
    PathVehicles() = default;

    PathVehicles(PathHost& host,
                 const std::vector<const formats::MapEntity*>& markers);

    const std::map<int, PathVehicle>& all() const { return all_; }
    int count() const { return static_cast<int>(all_.size()); }
    PathVehicle* get(int marker);
    const PathVehicle* get(int marker) const;

    /// One frame of every machine, the player's feet at `player`.
    void tick(float dt, const retroeng::Vec3& player);

    /// Every machine's progress, by actor-marker offset (a save).
    std::vector<PathVehicleSnapshot> snapshot() const;

    /// The machines' state for the per-tick state hash (an unordered sum, no
    /// allocation).
    void hash_into(retroeng::StateHash& h) const;

    /// Puts a snapshot back; a machine the map does not have is ignored.
    void restore(const std::vector<PathVehicleSnapshot>& vehicles);

    /// Where the machine of the marker at `marker` stands and faces.
    bool try_get_pose(int marker, retroeng::Vec3& position, float& yaw) const;

    /// The robot of the marker died: its machine stops.
    void kill(int marker);

private:
    std::map<int, PathVehicle> all_;
};

}  // namespace skynet::behaviour
