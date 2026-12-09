#pragma once

// Port of SkyNet.Game/Net/DmLevel.cs: the level's state on the wire
// (DmMsg::level_state), the server's level in a network game (the host's own
// LevelBehaviour plays in LevelRole::Server, its changes go out as deltas, a
// joiner gets the whole overlay, the other players' use keys and shots come in
// as intents and their bodies are swept for walk-in triggers) and a client's
// copy (the server's overlay and deltas laid down through the behaviour's own
// listener).

#include <functional>
#include <map>
#include <optional>
#include <set>
#include <vector>

#include "retroeng/core/math.h"
#include "retroeng/net/net_reader.h"
#include "retroeng/net/net_writer.h"
#include "world/behaviour/level_behaviour.h"
#include "net/dm_server.h"

namespace skynet::net {

using retroeng::Vec3;

/// The level's state on the wire: the server's rows of the records that
/// changed (whole false, a delta) or of every record that differs from the map
/// as it starts (true, a late joiner's overlay), and the cues its chains ran.
/// Rows are sorted by offset, so one state always gives the same bytes. reset
/// (a NEW ROUND, always whole): the client puts its level back to how the arena
/// started before it lays the rows down.
struct LevelUpdate {
    /// A message holds at most this many rows (the overlay of the biggest map
    /// is far less).
    static constexpr int max_records = 16384;

    bool whole = false;
    int signature = 0;
    std::vector<behaviour::LevelNetRecord> records;
    std::vector<int> fired;
    bool reset = false;

    /// Writes DmMsg::level_state and the body.
    void write(retroeng::net::NetWriter& w) const;

    /// The message's body read back (after its id); throws NetReadException on
    /// a short or bad one, as every handler's read does.
    static LevelUpdate read(retroeng::net::NetReader& r);
};

/// The server's level in a network game (the Godot port's M5): the host's own
/// LevelBehaviour plays as in the campaign, in LevelRole::Server. Each frame
/// what changed goes out as a delta; a joiner gets the whole overlay after its
/// welcome; the other players' use keys and shots on records come in as
/// intents, are checked like every client input, and run through the level's
/// own entry points; their bodies (and the bots') are swept for the walk-in
/// triggers from their poses.
class DmLevelServer {
public:
    /// How far an intent's eye, or the record it names, may stand from the
    /// server's last pose of the sender (net_game.gd TRIGGER_REACH: the pickup
    /// reasoning at vehicle range).
    static constexpr float trigger_reach = 1400.0f;

    /// `reset` puts the level back to the arena's start on a NEW ROUND (the
    /// host's session also re-arms its breakables and loops); null: the
    /// behaviour alone.
    explicit DmLevelServer(
        behaviour::LevelBehaviour& behaviour,
        std::function<void(const behaviour::BehaviourSnapshot&)> reset =
            nullptr);

    behaviour::LevelBehaviour& behaviour() { return *behaviour_; }
    const behaviour::LevelBehaviour& behaviour() const { return *behaviour_; }

    int signature() const { return signature_; }

    /// Intents run (for tests and the log).
    int intents_run() const { return intents_run_; }

    /// Every record that differs from the map as it started: a joiner's
    /// overlay.
    LevelUpdate overlay() const;

    /// What changed since the last call, and the cues run; nullopt when nothing
    /// did (a quiet arena sends nothing at all).
    std::optional<LevelUpdate> delta();

    /// A client's use key: an admitted sender within its budget, alive, its eye
    /// a real place near where the server last saw it, the record it aims at
    /// (if any) one the map has, within reach. What the record itself allows
    /// (its measure, its state bits) is the level's.
    bool client_use(DmServer& server, int id, const Vec3& eye, int aimed);

    /// A client's shot on record `off`: alive (or just killed with a shot in
    /// the air), within budget, a record the map has within ray range of the
    /// sender, a real positive amount clamped like a hit on a player.
    bool client_hit(DmServer& server, int id, int off, float damage);

    /// NEW ROUND (docs/multiplayer.md, the owner's rule): the level back to how
    /// the arena started (doors shut, switches back, breakables whole) and the
    /// update every client gets for it: a LevelUpdate::reset (each client puts
    /// its own copy back to its start) with the overlay over that start, which
    /// is empty unless the start itself differs.
    LevelUpdate reset();

    /// Who a level blast struck, and for how much.
    struct Struck {
        int victim = 0;
        float points = 0.0f;
    };

    /// A broken record's radial blast on the bodies (the server owns level
    /// blasts): every living player whose middle (a driver's vehicle's) lies
    /// within the blast's reach and in a clear line takes DOS's falloff,
    /// credited to whoever broke `source` (0 = the world), with
    /// DmProtocol::level_blast_weapon.
    std::vector<Struck> blast(
        DmServer& server, int source, const Vec3& at, float strength,
        std::function<bool(const Vec3&, const Vec3&)> clear = nullptr);

    /// The walk-in sweep for every living body but the host's own (which its
    /// tick sweeps): the clients from their last pose, the bots from theirs. A
    /// body that has just come to life is pre-latched where it stands, as a
    /// spawn is.
    void sweep(DmServer& server);

private:
    behaviour::LevelBehaviour* behaviour_ = nullptr;
    std::vector<int> offsets_;
    /// Every record as the arena started, and as last sent.
    std::map<int, behaviour::LevelNetRecord> start_;
    std::map<int, behaviour::LevelNetRecord> sent_;
    std::set<int> awake_;
    behaviour::BehaviourSnapshot start_state_;
    std::function<void(const behaviour::BehaviourSnapshot&)> reset_;
    int signature_ = 0;
    int intents_run_ = 0;
};

/// A client's level in a network game: LevelRole::Client, the server's overlay
/// laid down once, its deltas shown as they come. An overlay of another map
/// file is refused, and so is everything after it: this peer's map then stays
/// as its own files have it.
class DmLevelClient {
public:
    /// `send` carries a client's intents to the server (the behaviour's
    /// intent); `reset` puts this copy back to the arena's start on the
    /// server's NEW ROUND.
    DmLevelClient(
        behaviour::LevelBehaviour& behaviour,
        std::function<void(const behaviour::LevelIntent&)> send,
        std::function<void(const behaviour::BehaviourSnapshot&)> reset =
            nullptr);

    behaviour::LevelBehaviour& behaviour() { return *behaviour_; }
    const behaviour::LevelBehaviour& behaviour() const { return *behaviour_; }

    /// Every record that differs from the map as it started here, as the
    /// server's overlay would carry it.
    LevelUpdate overlay() const;

    /// False once the server's rows turned out to be of other map data.
    bool in_step() const { return in_step_; }

    /// NEW ROUND resets laid down so far.
    int resets() const { return resets_; }

    /// Rows applied so far.
    int applied() const { return applied_; }

    /// Lays one update over the level; false when it is refused (other map
    /// data).
    bool apply(const LevelUpdate& update);

private:
    behaviour::LevelBehaviour* behaviour_ = nullptr;
    int signature_ = 0;
    behaviour::BehaviourSnapshot start_state_;
    std::function<void(const behaviour::BehaviourSnapshot&)> reset_;
    std::map<int, behaviour::LevelNetRecord> start_;
    bool in_step_ = true;
    int resets_ = 0;
    int applied_ = 0;
};

}  // namespace skynet::net
