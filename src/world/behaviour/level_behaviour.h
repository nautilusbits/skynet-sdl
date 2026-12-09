#pragma once

// Port of SkyNet.Game/Behaviour/LevelBehaviour.cs: the entity logic of one
// level: every MAP record's live state, act and link bytes, the action chains
// walked as DOS ObjFlipLink walks them, and the handlers of the 0x59b00
// table: movers, gates and proximity triggers, walk-on pads, exits, lights,
// destructibles, demolition, messages and the objective counter. Ported from
// the Godot port (trigger_runtime.gd, behaviour.gd and the node scripts of
// scripts/level/), whose rules it follows, deviations included.
//
// Deterministic and headless: ticked by the fixed loop, no rendering; what it
// does goes out through BehaviourListener, and the level draws and collides
// movable entities through EntityPoses. The path vehicles drive it through
// PathHost.
//
// The Net partial (LevelBehaviour.Net.cs) is here too: who plays a level (the
// campaign's local role, a network server's or a client's), the intents a
// client sends, and the wire rows (LevelNetRecord) a server captures and a
// client lays down.

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "retroeng/core/math.h"
#include "retroeng/core/sim_random.h"
#include "retroeng/core/state_hash.h"
#include "formats/game_data.h"
#include "formats/map_file.h"
#include "formats/transfrm_prs.h"
#include "world/behaviour/act_rules.h"
#include "world/behaviour/behaviour_events.h"
#include "world/behaviour/behaviour_model.h"
#include "world/behaviour/behaviour_snapshot.h"
#include "world/behaviour/dynamic_colliders.h"
#include "world/behaviour/mission_progress.h"
#include "world/behaviour/path_vehicle.h"

namespace skynet::behaviour {

/// What the behaviour needs of the player each tick, in level axes.
struct PlayerProbe {
    /// The feet (PlayerController::position()).
    retroeng::Vec3 feet{};
    /// The eye: gates and proximity triggers measure from it, true 3D.
    retroeng::Vec3 eye{};
    /// The record the feet stand on (PlayerController::floor_owner), -1 none:
    /// walk-on pads and lifts.
    int floor_owner = -1;
    /// The use key went down this tick.
    bool use_pressed = false;
    /// The record the crosshair ray hit within ActRules::use_ray when the key
    /// went down, -1 none.
    int aimed_owner = -1;
};

/// A mover's travel so far (units or 11-bit angle units, 0 .. span), its span
/// and its next direction.
struct MoverTravel {
    float progress = 0.0f;
    float span = 0.0f;
    float dir = 0.0f;
};

/// Who plays a level (the Godot port's Behaviour.net_role). The campaign is
/// always Local.
enum class LevelRole : std::uint8_t {
    /// Nobody else watches: the level runs and writes as it always has.
    Local,
    /// A network game's server: the same, plus the cues it fires are kept for
    /// the wire and the other players' bodies are swept by body_prox().
    Server,
    /// A network game's client: the level shows the server's state (movers
    /// animate, lights flicker) and writes nothing of its own; the use key and
    /// the shots on records become intents for the server.
    Client,
};

enum class LevelIntentKind : std::uint8_t {
    /// The use key went down at the intent's eye with the crosshair on the
    /// intent's record (-1 none).
    Use = 0,
    /// A weapon struck the record for the intent's damage.
    Hit = 1,
};

/// A client's hand on the level (net_game.gd _c_trigger): an intent, never a
/// result.
struct LevelIntent {
    LevelIntentKind kind = LevelIntentKind::Use;
    int record = -1;
    retroeng::Vec3 eye;
    float damage = 0.0f;
};

/// What a LevelNetRecord's flags hold.
enum class NetRecordFlags : std::uint16_t {
    None = 0,
    Spent = 1,
    CueSpent = 2,
    Hidden = 4,
    NoCollide = 8,
    Turned = 16,
    HasHp = 32,
    Wreck = 64,
    Mover = 128,
    Light = 256,
};

inline constexpr NetRecordFlags operator|(NetRecordFlags a, NetRecordFlags b) {
    return static_cast<NetRecordFlags>(static_cast<std::uint16_t>(a) |
                                       static_cast<std::uint16_t>(b));
}
inline constexpr NetRecordFlags operator&(NetRecordFlags a, NetRecordFlags b) {
    return static_cast<NetRecordFlags>(static_cast<std::uint16_t>(a) &
                                       static_cast<std::uint16_t>(b));
}
inline NetRecordFlags& operator|=(NetRecordFlags& a, NetRecordFlags b) {
    a = a | b;
    return a;
}

/// One record's whole live state as the wire carries it (the Godot port's
/// trigger delta, one row per record): the state, act and link bytes, ObjHit's
/// pool, what is spent, hidden, out of the collision or turned, a wreck's
/// stage, a mover's travel and next direction, a light's enable word and
/// intensity. A mover's travel rides along but is not news by itself
/// (same_as()): every peer animates it from the bit, as the Godot port's movers
/// do.
struct LevelNetRecord {
    int offset = 0;
    std::uint8_t state = 0;
    std::uint8_t act = 0;
    int link = 0;
    NetRecordFlags flags = NetRecordFlags::None;
    float hp = 0.0f;
    std::uint8_t stage = 0;
    float accum = 0.0f;
    float progress = 0.0f;
    std::int8_t dir = 0;
    bool running = false;
    int light_enable = 0;
    int light_intensity = 0;

    bool has(NetRecordFlags f) const { return (flags & f) != NetRecordFlags::None; }

    /// The same state for the wire: everything but a mover's travel and
    /// running flag, which every peer steps itself between the bit's changes.
    bool same_as(const LevelNetRecord& o) const {
        return offset == o.offset && state == o.state && act == o.act &&
               link == o.link && flags == o.flags && hp == o.hp &&
               stage == o.stage && accum == o.accum && dir == o.dir &&
               light_enable == o.light_enable &&
               light_intensity == o.light_intensity;
    }

    /// Every field (a record's own equality: the overlay compares these).
    bool operator==(const LevelNetRecord& o) const {
        return same_as(o) && progress == o.progress && dir == o.dir &&
               running == o.running;
    }
    bool operator!=(const LevelNetRecord& o) const { return !(*this == o); }
};

class LevelBehaviour final : public EntityPoses, public behaviour::PathHost {
public:
    /// The caller keeps `map`, `transfrm` and `mission` alive for the
    /// behaviour's life. `listener` may be null (an EffectLog is owned then);
    /// `random` may be null (a SimRandom seeded with `seed` is owned then).
    LevelBehaviour(const formats::MapFile& map,
                   const formats::TransfrmPrs& transfrm,
                   MissionProgress& mission,
                   BehaviourListener* listener = nullptr, int seed = 1,
                   retroeng::SimRandom* random = nullptr);

    /// Builds the behaviour of a parsed map with the data's TRANSFRM.PRS (the
    /// behaviour owns it).
    static std::unique_ptr<LevelBehaviour> create(
        const formats::GameData& data, const formats::MapFile& map,
        MissionProgress& mission, BehaviourListener* listener = nullptr);

    LevelBehaviour(const LevelBehaviour&) = delete;
    LevelBehaviour& operator=(const LevelBehaviour&) = delete;
    LevelBehaviour(LevelBehaviour&&) = delete;
    LevelBehaviour& operator=(LevelBehaviour&&) = delete;

    const formats::MapFile& map() const override { return *map_; }
    const formats::TransfrmPrs& transfrm() const { return *transfrm_; }
    MissionProgress& mission() { return *mission_; }
    const MissionProgress& mission() const { return *mission_; }

    /// The marker-path vehicles (AI state 11), ticked here after the spawns.
    behaviour::PathVehicles& paths() { return paths_; }
    const behaviour::PathVehicles& paths() const { return paths_; }

    /// An exit was taken: the level asks for its map change once.
    bool exit_taken() const { return exit_taken_; }
    const std::optional<ExitRequest>& pending_exit() const {
        return pending_exit_;
    }

    std::vector<int> movers() const;
    std::vector<int> exits() const;
    std::vector<int> triggers() const;

    // ---------------------------------------------------------------- reading

    int state(int off) const;
    int act(int off) const;
    int link(int off) const override;
    bool enabled(int off) const override;
    /// Enabled now, or armed by a chain earlier in this tick.
    bool fires(int off) const;
    bool spent(int off) const;
    bool has_hp(int off) const;
    float hp(int off) const;
    NodeKind kind_of(int off) const;
    int stage_of(int off) const;
    /// A mover's travel so far and its next direction; zeros when the record
    /// is not a mover.
    MoverTravel mover_progress(int off) const;
    bool mover_running(int off) const;
    /// Is a light on (variant-2 enable word positive, flicker phase on)?
    bool light_on(int off) const;
    int light_intensity(int off) const;
    /// Does the behaviour run this light (a variant-2 record with a light
    /// act)?
    bool has_light(int off) const;

    /// Can a weapon still damage this record?
    bool is_damageable(int off) const;
    /// Is this wall switch turned to its ON face (BehaviourModel::is_switch)?
    bool switch_on(int off) const;

    void clear_enable_of(int offset) override;
    /// A path vehicle ran its path out at `last`, whose link reaches `end`.
    void path_ended(int vehicle, int last, int end) override;

    bool try_get_pose(int offset, EntityPose& pose) const override;
    /// As above, the movers drawn `alpha` between the last two ticks
    /// (Interpolation; 1: the tick's own places).
    bool try_get_pose(int offset, float alpha,
                      EntityPose& pose) const override;

    /// A tick's start: every mover's place becomes the one the frames glide
    /// from.
    void keep_poses();

    // ---------------------------------------------------------------- network
    // (LevelBehaviour.Net.cs; docs/multiplayer.md step 8; the Godot port's M5
    // trigger state): the record rows the wire carries, a client's application
    // of them through the same listener a local change speaks to, and the
    // server's entry points for the other players.

    /// Who plays this level; Local unless a network game says so.
    LevelRole role() const { return role_; }
    void set_role(LevelRole role) { role_ = role; }

    /// A server's own player (the host's id): whoever strikes a record when no
    /// other player's intent or blast is being run (current_actor()). 0 =
    /// nobody (the world).
    int local_actor = 0;

    /// Who is striking records now: the player whose intent or whose broken
    /// record's blast is running (run_as()), else local_actor.
    int current_actor() const { return actor_ ? *actor_ : local_actor; }

    /// Runs `action` with `actor` as the one striking records: a client's hit
    /// intent, or a broken record's blast (credited to whoever broke it).
    void run_as(int actor, const std::function<void()>& action);

    /// The player who last struck record `off` on a server (0 = none, the
    /// world): a level blast is theirs, so a death in it is their kill.
    int breaker_of(int off) const;

    /// A network game's NEW ROUND: the level back to `start` (the snapshot
    /// taken when the arena started), the hitters forgotten.
    void reset_to(const BehaviourSnapshot& start);

    /// A client's way to the server (the Client role only).
    std::function<void(const LevelIntent&)> intent;

    /// Every record the behaviour keeps state for, in file order.
    std::vector<int> records() const;

    /// Where record `off` stands; false when the map has no such record.
    bool try_position_of(int off, retroeng::Vec3& at) const;

    /// A fingerprint of the map file the records come from (offsets and their
    /// authored bytes): a server's rows are refused whole by a client that
    /// loaded other data (graph_sha).
    int map_signature() const;

    /// Record `off`'s live state as a wire row.
    LevelNetRecord capture(int off) const;

    /// The cues the server's chains ran since the last call (sounds, voices,
    /// loops): a one-shot's bit goes up and down inside one tick, so no row
    /// could tell a client about it.
    std::vector<int> take_fired();

    /// A server's row laid over this level, shown through the listener by the
    /// paths a local change takes. Records the map does not have are ignored.
    void apply_net(const LevelNetRecord& r, bool present = true);

    /// A cue the server's chain ran (take_fired()), played here as the
    /// record's own fire plays it, with no state of its own.
    void present_fire(int off);

    /// Another player's use key, on the server: the record under the crosshair
    /// (a wall button or a prop whose state bit 1 answers), else the nearest
    /// wall button in its measure, then every 0xEF gate whose measure holds
    /// the eye. A gate that leads to a doorway is left alone: an arena is one
    /// map and a client asks for no map change.
    bool remote_use(const retroeng::Vec3& eye, int aimed);

    /// The walk-in sweep for a body that is not this machine's player (a
    /// client's, from its pose; a bot's), on the server: the 0xF1/0xF2 chain
    /// triggers measure one eye in DOS; here each body has its own latch, so
    /// one standing inside a radius does not hold it shut for another.
    void body_prox(int body, const retroeng::Vec3& eye);

    /// A body put down (a spawn): its latches start from where it stands.
    void arm_body(int body, const retroeng::Vec3& eye);

    /// A body gone from the game.
    void forget_body(int body);

    // ---------------------------------------------------------------- save and
    // load

    /// The level's whole live state, for a save. Taken between ticks: nothing
    /// armed, no use edge pending.
    BehaviourSnapshot snapshot() const;

    /// The behaviour's whole state folded into `h` for the per-tick state
    /// hash: what snapshot() keeps and the armed records, each table hashed as
    /// an unordered set, without allocating.
    void hash_into(retroeng::StateHash& h) const;

    /// Puts a snapshot of the same map back onto a freshly built behaviour
    /// (one that has not been started: the saved state already holds what the
    /// start did). Records the map does not have are ignored; the movers'
    /// poses follow their travel; no cue runs.
    void restore(const BehaviourSnapshot& s);

    // ---------------------------------------------------------------- start

    /// The level comes up: an exit laid down armed is disarmed, every other
    /// node whose bit is up runs its cue once (ambient loops start). Then the
    /// proximity triggers and doorways around the spawn point are pre-latched,
    /// so the player does not bounce straight back through the gate he arrived
    /// by.
    void start(const retroeng::Vec3& feet, const retroeng::Vec3& eye);

    /// Pre-latch: the triggers whose measure holds the eye and the doorways
    /// the feet touch count as already entered.
    void arm(const retroeng::Vec3& feet, const retroeng::Vec3& eye);

    // ---------------------------------------------------------------- the tick

    /// One fixed tick. Returns how far a lift or a moving floor under the feet
    /// carried the player this tick (add it to the position).
    retroeng::Vec3 tick(float dt, const PlayerProbe& player);

    /// Activates a trigger by the key (trigger.gd prox_use). A wall button is
    /// reached by the crosshair and needs no distance; any other measured
    /// trigger needs the eye inside it.
    bool prox_use(int off, const retroeng::Vec3& eye, bool aimed = false);

    /// A record whose state bit 0x10 owns the floor under the feet: clear the
    /// bit and walk its chain, once (FUN_00139d5e).
    void walk_on(int off);

    /// The 0xF0 record a chain from `off` reaches, -1 none.
    int chain_exit(int off) const;

    /// The map switch was refused: the level may ask again.
    void exit_refused();

    /// ObjFlipLink (FUN_001394aa): walk the chain from `start`, the start
    /// included, toggling bit 0 of each record (an 0xEF gate stays live) and
    /// running the cue of each one that goes up as it is reached; the walk
    /// stops after an actor.
    void flip(int start);

    // ---------------------------------------------------------------- damage

    /// ObjHit (v1.01 0x139819, v1.00 0x139019): a weapon or a blast hits record
    /// `off` for `damage` points. True when it answered.
    bool hit(int off, float damage);

    /// A destroyed robot's own act (the start marker's sub+4, handed to its
    /// actor by EnemiesStartMarked 0x12a439 and run by ObjHit when the last hit
    /// point goes).
    void robot_act(int act, int marker);

    /// Act 0x1B: hp = max(hp, 1), then ObjHit with hp + 1 (handler 0x1380bf).
    void demolish(int off);

    // ---------------------------------------------------------------- colliders

    /// The records the static collision grid must leave out
    /// (LevelCollision::build(data, map, wld, behaviour.is_dynamic)).
    bool is_dynamic(const formats::MapEntity& e) const;

    /// The colliders of the dynamic meshes, one body per record with a
    /// triangle list per stage, gathered through this behaviour's poses.
    DynamicColliders build_colliders(const formats::GameData& data);

private:
    struct MoverState {
        const formats::MapEntity* entity = nullptr;
        MoverParams p;
        retroeng::Vec3 base;
        retroeng::Vec3 euler;
        float progress = 0.0f;
        /// The progress at the previous tick's end (render interpolation; never
        /// simulated).
        float previous = 0.0f;
        float dir = 1.0f;
        bool running = false;
        retroeng::Mat4 delta = retroeng::Mat4::identity();
    };

    struct TriggerState {
        bool latched = false;
        bool edge_done = false;
        bool exit_walked = false;
    };

    struct WreckState {
        int stages = 0;
        int stage = 0;
        float accum = 0.0f;
    };

    struct LightState {
        int enable = 0;
        int intensity = 0;
        bool fx_showing = false;
        bool fx_on = true;
        bool announced = false;
    };

    // ---------------------------------------------------------------- the tick
    /// A client's tick: what only shows the server's state (the flickering
    /// lights, the movers stepping from their bit) and the use key as an
    /// intent; no sweep, no chain, no exit.
    retroeng::Vec3 client_tick(float dt, const PlayerProbe& player);
    void note_hitter(int off);
    void use(const PlayerProbe& player);
    /// A prop with state bit 1 answers the key (Behaviour.on_player_activate).
    bool activate_prop(int off);
    void use_nearby(const retroeng::Vec3& eye);
    void prox_tick(const retroeng::Vec3& eye);
    void prox_watch(int off, const retroeng::Vec3& eye);
    /// The first 0xEF gate in reach of the eye whose chain ends in a doorway.
    int gate_to_exit(const retroeng::Vec3& eye) const;
    /// A gate whose chain ends in a doorway: walk the chain once, then take
    /// the doorway if the walk did not (Behaviour.use_exit_through).
    bool use_exit_through(int gate);
    bool runs(int off) const;
    /// The tail of the 0xEF handler (v1.01 0x13870b, after its ObjFlipLink):
    /// a variant-1 gate with state bit 3 turns its yaw half round, every press
    /// (BehaviourModel::is_switch). Only the use-key handler does it: a
    /// walk-on pad or a chain reaching the gate does not.
    void turn_switch(int off);
    /// A turned switch's move from where the map placed it: the yaw plus
    /// 0x400.
    static retroeng::Mat4 switch_delta(const formats::MapEntity& e);
    bool is_wall_button(int off) const;
    float measure(int off) const;
    bool inside(int off, const retroeng::Vec3& eye) const;
    retroeng::Vec3 position_of(int off) const;

    // exits
    bool within(int off, const retroeng::Vec3& feet) const;
    void exit_tick(const retroeng::Vec3& feet, bool use);
    bool fire_exit(int off);

    // ObjFlipLink and cues
    /// One record's own one-shot cue (runtime.fire): the cue runs, its bit
    /// clears the way its handler clears it (the rule of the act the map
    /// authored), a hint or objective retires.
    void fire(int off);
    void set_state(int off, int value);
    void clear_enable(int off);

    // movers
    retroeng::Vec3 mover_tick(float dt, const retroeng::Vec3& feet,
                              int floor_owner);
    /// mover.gd mover_watch: while the bit is up, travel to the far end (or
    /// back), then clear the bit and reverse; a continuous rotator turns for
    /// as long as the bit is up.
    void mover_watch(int off, MoverState& m, float dt);
    static void apply(MoverState& m);
    /// A mover's transform at `progress` (apply()'s, without touching it).
    static retroeng::Mat4 mover_delta(const MoverState& m, float progress);
    /// The transform drawn at `alpha` between the last two ticks.
    static retroeng::Mat4 drawn_delta(const MoverState& m, float alpha);
    /// DOS axis -> level axes: X -> +X, Y (down) -> -Y, Z -> -Z.
    static retroeng::Vec3 dos_axis(int axis);

    // lights, relays, spawns, water
    void light_tick(float dt);
    void light_watch(int off, LightState& l, bool fx);
    void relay_tick();
    void spawn_tick();
    void water_tick();

    // damage
    void destruct_tick();
    void demolish_tick();
    /// One stage on (handler 0x120833): the counter takes 16, the stage is
    /// counter / 16, up to the last TRANSFRM.PRS frame, where it stays (the
    /// record is not spent by it: its hit points still drain). False when the
    /// wreck is already at its last stage.
    bool advance(int off);
    /// A chain strikes a wreck (destructible.gd break_down): one stage;
    /// reaching the last one spends it, its final mesh left standing.
    void break_down(int off);
    /// The hit points ran out (or a chain broke a wreck down): the destruction
    /// event, and with `removed` the record leaves the world.
    void destroy(int off, bool removed = true);

    static void refill(std::set<int>& set, const std::vector<int>& values);

    const formats::MapFile* map_ = nullptr;
    const formats::TransfrmPrs* transfrm_ = nullptr;
    MissionProgress* mission_ = nullptr;
    BehaviourListener* out_ = nullptr;
    std::unique_ptr<formats::TransfrmPrs> owned_transfrm_;
    std::unique_ptr<EffectLog> owned_out_;
    retroeng::SimRandom* random_ = nullptr;
    retroeng::SimRandom owned_random_;

    std::map<int, int> state_;
    std::map<int, int> act_;
    std::map<int, int> link_;
    std::map<int, float> hp_;
    std::set<int> spent_;
    std::set<int> armed_;

    std::map<int, NodeKind> kind_;
    std::map<int, MoverState> movers_;
    std::map<int, TriggerState> triggers_;
    std::vector<int> prox_;
    std::vector<int> exits_;
    std::map<int, bool> touching_;
    std::map<int, WreckState> wrecks_;
    std::map<int, LightState> lights_;
    std::vector<int> relays_;
    std::vector<int> water_;
    std::vector<int> spawns_;
    std::vector<int> rams_;
    std::vector<int> demolishers_;
    std::set<int> cue_spent_;
    std::set<int> vehicles_;
    std::set<int> hidden_;
    std::set<int> no_collide_;
    /// The wall switches showing their back (ON) face: turned half round by a
    /// press.
    std::set<int> turned_;
    bool use_edge_ = false;
    float light_clock_ = 0.0f;

    bool exit_taken_ = false;
    std::optional<ExitRequest> pending_exit_;

    // The Net partial's state.
    LevelRole role_ = LevelRole::Local;
    std::vector<int> fired_;
    std::map<int, std::set<int>> body_latched_;
    std::map<int, int> hit_by_;
    std::optional<int> actor_;

    behaviour::PathVehicles paths_;
};

}  // namespace skynet::behaviour
