#pragma once

// Port of SkyNet.Game/Net/DmServer.cs: the deathmatch rules, owned by the
// server (the Godot port's net_game.gd, server half): the roster, health and
// armour, frags and points, deaths and respawns, the arena's items and their
// return, the time and frag limits. No network here — DmHost turns the events
// into messages — and no clock of its own: update() moves time on, so tests
// drive it by hand. Bots are players with negative ids; the world is id 0.

#include <array>
#include <cstdint>
#include <functional>
#include <limits>
#include <map>
#include <optional>
#include <random>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "retroeng/core/math.h"
#include "retroeng/net/token_bucket.h"
#include "net/dm_arena.h"
#include "net/dm_protocol.h"
#include "net/dm_state.h"

namespace skynet::net {

using retroeng::Vec3;

class DmServer {
public:
    /// The first bot id; the next ones go down from it.
    static constexpr int first_bot_id = -1;

    /// The host's own player.
    static constexpr int host_id = 1;

    /// The Godot port's bot names.
    static const std::array<const char*, 12>& bot_names();

    explicit DmServer(DmSettings settings,
                      std::uint32_t seed = std::random_device{}());

    DmSettings& settings() { return settings_; }
    const DmSettings& settings() const { return settings_; }

    /// Seconds since the server started (the clock update() advances).
    double now() const { return now_; }

    /// Seconds left of a timed round (0 without a time limit).
    double time_left() const { return time_left_; }
    bool match_running() const { return match_running_; }

    const std::map<int, DmPlayer>& players() const { return players_; }
    std::map<int, DmPlayer>& players() { return players_; }
    const std::map<int, DmPickup>& pickups() const { return pickups_; }
    std::map<int, DmPickup>& pickups() { return pickups_; }
    const std::vector<DmSpawn>& spawns() const { return spawns_; }

    /// The arena's jeeps and HKs (step 9), by key (1-based, DOS's vehicle
    /// index).
    const std::map<int, DmVehicle>& vehicles() const { return vehicles_; }
    std::map<int, DmVehicle>& vehicles() { return vehicles_; }

    // ---- events (DmHost sends them; a test watches them) ----

    std::function<void(const DmPlayer&)> player_added;
    std::function<void(int)> player_removed;
    /// A player's health or armour changed: (player, attacker; 0 = a pickup
    /// or the world).
    std::function<void(int, int)> health_changed;
    /// (victim, killer, weapon).
    std::function<void(int, int, int)> died;
    /// (player, spawn).
    std::function<void(int, const DmSpawn&)> respawned;
    /// (key, taker).
    std::function<void(int, int)> pickup_taken;
    std::function<void(int)> pickup_spawned;
    std::function<void(const DmPickup&)> pickup_added;
    /// The whole seconds left changed (timed rounds only).
    std::function<void(int)> time_changed;
    std::function<void(const std::string&)> match_over;
    std::function<void()> restarted;
    std::function<void(int, DmClass)> class_changed;
    /// A vehicle's state changed (a seat, its place, its hull, a wreck, a new
    /// round).
    std::function<void(const DmVehicle&, DmVehicleEvent)> vehicle_changed;
    /// A hit landed, on foot or on the hull: (victim, attacker; 0 = the
    /// world).
    std::function<void(int, int)> hurt;

    bool is_bot(int id) const { return id < 0; }

    bool is_alive(int id) const;

    float max_health_of(int id) const;

    int humans() const;
    int bot_count() const;

    // ---- roster ----

    /// Adds a human with `id` (the host 1, clients from 2), under a name no
    /// one else has (a number appended); null when the id is taken or the
    /// server is full.
    /// `avatar` is the avatar asked for (1..13); one not of `cls` is the
    /// class's default.
    DmPlayer* add_human(int id, std::string_view name, DmClass cls,
                        int avatar = 0);

    /// A bot (negative id), spawned at once when the arena is up, in one of its
    /// class's avatars.
    DmPlayer* add_bot(std::optional<DmClass> cls = std::nullopt);

    void remove_player(int id);

    // ---- the arena ----

    /// The map is up on the server: its spawns, its vehicles (place_vehicles),
    /// and its items on the marker-100 spots as SKYNET.EXE lays them out
    /// (DmItemLayout: one item a spot, no random choice, the NETLEVEL counts
    /// per category; what does not fit is left out).
    void set_arena(const DmArena& arena);

    /// `id` has the arena loaded: its first spawn, once per player.
    void level_ready(int id);

    // ---- poses ----

    /// A pose from its owner (or a bot); the flags as the server knows them
    /// come back (moving / firing are the owner's word, dead is the server's).
    int pose(int id, const Vec3& pos, float yaw, float pitch, int flags,
             float car_yaw = std::numeric_limits<float>::quiet_NaN());

    int server_flags(int id, int flags);

    /// A client's pose, checked: within its budget and a place in an arena.
    bool client_pose(int id, const Vec3& pos, float yaw, float pitch, int flags,
                     float car_yaw = std::numeric_limits<float>::quiet_NaN());

    /// A client's pose, checked: within its message budget, a place in an
    /// arena, and no farther from the last accepted pose than its body can
    /// have gone (TravelGuard, the owner's rule: a forged pose must not put it
    /// next to an item or a button). A move beyond that is clamped to what the
    /// body could have done and logged; a far pose in the second after a
    /// respawn (one sent before the client saw it) is dropped. While dead the
    /// body stays where it fell. `accepted` is the place the server keeps and
    /// relays.
    bool client_pose(int id, const Vec3& pos, float yaw, float pitch, int flags,
                     float car_yaw, Vec3& accepted);

    // ---- the travel guard ----

    /// Lag slack on the top speed (poses bunch up, the clocks differ).
    static constexpr float travel_slack = 1.5f;
    /// Seconds of travel a body may save up (a late burst of poses), plus a
    /// fixed margin (a step-out beside a vehicle, the spawn nudge).
    static constexpr float travel_burst = 0.5f;
    static constexpr float travel_margin = 64.0f;
    /// The downward budget: a long fall (gravity 392 u/s^2, no terminal speed
    /// in DOS's figures).
    static constexpr float fall_rate = 3000.0f;
    /// After a respawn, a far pose this long is taken for a stale one (sent
    /// before the client saw it).
    static constexpr double respawn_fresh = 1.0;

    /// The travel guard is on (tests that place bodies by hand turn it off).
    bool limit_travel = true;

    /// Clamped and dropped client poses so far (the log tells of them; tests
    /// count them).
    int poses_clamped() const { return poses_clamped_; }
    int poses_dropped() const { return poses_dropped_; }

    /// Lines for the host's log (a clamped pose); null: silent.
    std::function<void(const std::string&)> warned;

    /// The pace of `id`'s class on foot under the game's CLASSES
    /// (DmProtocol::speed_factor: BALANCED's TERMINATOR 0.9, else 1).
    float speed_of(int id) const;

    /// The top speed of `id`'s body (units a second, horizontal): on foot
    /// DOS's run with the run sidestep (400 and 310) times the class's pace; a
    /// jeep its top speed (683.6), an HK its speed with the run sidestep (800
    /// and 550).
    float top_speed(int id) const;

    // ---- shots and damage ----

    /// A client's shot, to be drawn by everyone else: within budget, from a
    /// real place along a real direction, near where the server has the
    /// shooter, with a weapon it can fire (the bots hear the shot there and
    /// weigh the shooter's weapon).
    bool client_fire(int id, int weapon, const Vec3& from, const Vec3& dir);

    /// A hit a client says it scored (the shooter detects hits). Where a
    /// forged one stops: an admitted shooter alive (or killed a moment ago
    /// with a shot in the air), a real positive amount capped at
    /// DmProtocol::max_hit_damage, a victim within ray range, and a damage
    /// budget a second.
    bool client_hit(int id, int victim, float damage, int weapon);

    /// Killed a moment ago: a rocket still in the air when its shooter died
    /// counts.
    bool in_shot_grace(int id) const;

    /// A hit the server trusts (its own player, a bot, the world): through the
    /// armour, a death at zero. False when it did nothing (no round, no such
    /// player, already dead).
    bool hit(int victim, float damage, int attacker, int weapon);

    /// DOS armour (handler 0x122652, as Soldier::hurt): it wears by 82/65536
    /// per point of the hit and lets (1 - armour) of it through.
    static void apply_damage(DmPlayer& player, float points);

    /// The host's goal check (SKYNET.EXE v1.01 FUN_00121370, every frame):
    /// POINTS - the leader's points, KILLS - the leader's kills, LIVES - the
    /// most deaths anybody has, against the goal's limit; at the limit the
    /// round is over for everybody (0x121504: game-over bit, net message 0xc).
    /// TIME runs out in update(). A limit of 0 never ends it.
    void check_goal();

    // ---- respawn ----

    /// Back into the arena at the best spawn, full health, no armour, wearing
    /// a class picked during the last life.
    void respawn(int id);

    /// The spawn farthest from every living player, with up to 300 units of
    /// jitter so ties do not repeat.
    DmSpawn pick_spawn();

    /// A class and avatar for the next life (worn from the next spawn). An
    /// avatar not of the class (or 0) keeps the player's own when that is of
    /// the class, else the class's default.
    bool client_set_class(int id, DmClass cls, int avatar = 0);

    // ---- pickups ----

    /// A client says it walked over `key`: granted only when the server's last
    /// pose of it stands within reach.
    bool client_pickup(int id, int key);

    /// `by` takes `key`: health and armour are server state (DOS percentages
    /// and 1/65536 armour), ammo and weapons the taker's own. A replenished
    /// arena puts it back after DmProtocol::pickup_respawn s; a drop never
    /// comes back.
    bool pickup(int key, int by);

    /// A broken prop left item `sprite`: one more server pickup, taken once,
    /// never back. Null for a sprite that is no item or a place that is none.
    DmPickup* drop(int sprite, const Vec3& pos);

    // ---- vehicles (step 9) ----

    /// DOS's heading step between parked vehicles (0x130c5b: 0x80 of 2048 a
    /// vehicle).
    static const float vehicle_yaw_step;

    /// Parks the arena's vehicles as SKYNET.EXE v1.01 0x130b00 does: the first
    /// min(jeeps, jeep spots) jeep spots (marker 101) and then the first
    /// min(hks, HK spots) HK spots (marker 102), in marker order, no random
    /// choice; the heading starts at 0 and turns 0x80 more for each vehicle
    /// across the whole list.
    void place_vehicles(const std::vector<Vec3>& jeep_spots,
                        const std::vector<Vec3>& hk_spots);

    /// The vehicle `id` drives; null on foot.
    DmVehicle* vehicle_of(int id);
    const DmVehicle* vehicle_of(int id) const;

    /// A client's use key on vehicle `key`: within its budget and the server's
    /// last pose of it within DmProtocol::vehicle_reach of the vehicle.
    bool client_enter_vehicle(int id, int key);

    /// `id` takes the seat of `key`: one driver a vehicle, the first asker's
    /// (DOS's occupied bit, 0x130f01); alive, on foot, the vehicle whole.
    bool enter_vehicle(int id, int key);

    /// A client climbs out at `pos` (where the vehicle stays): a wild or
    /// far-off place is replaced by the server's last pose of it.
    bool client_leave_vehicle(int id, const Vec3& pos, float yaw);

    /// `id` leaves its seat; the vehicle stays parked at `pos`, heading `yaw`,
    /// for good (DOS 0x130e36: an abandoned vehicle never goes back to its
    /// marker).
    bool leave_vehicle(int id, const Vec3& pos, float yaw);

    // ---- chat ----

    /// A client's chat line: within budget, cleaned; nullopt to drop.
    std::optional<std::string> client_chat(int id, std::string_view text);

    // ---- the round ----

    void end_match(std::string_view reason);

    /// A new round on the same map: scores wiped, the drops gone, every item
    /// back, everybody respawned.
    void restart();

    /// Moves the clock on by `dt` seconds: respawns and item returns that are
    /// due, the round's time.
    void update(double dt);

    /// The scoreboard's order for the round's goal (rank).
    std::vector<const DmPlayer*> scoreboard() const;

    /// DOS's ranking (FUN_00121531 / FUN_0012159a: three keys, all best first,
    /// then the name): POINTS and TIME games by points, kills, fewest deaths;
    /// KILLS by kills, fewest deaths, points; LIVES by fewest deaths, kills,
    /// points. The id breaks a tie of names.
    static std::vector<const DmPlayer*> rank(
        const std::map<int, DmPlayer>& players, DmGoal goal);

    // ---- input budgets ----

    /// May admitted player `id` do `kind` now?
    bool gate(int id, DmProtocol::Limit kind);

private:
    struct TravelGuard {
        double at = 0.0;
        double budget = 0.0;
        double down = 0.0;
        double fresh_until = 0.0;
        double logged_at = -std::numeric_limits<double>::infinity();
    };

    /// A shot leaves this far from the feet at most beyond the travel budget
    /// (the eye, the muzzle, a vehicle's gun mount).
    static constexpr float fire_slack = 200.0f;
    /// The vehicle records (VehicleGuns): the jeep's laser and pod, the HK's
    /// two barrels and two pods.
    static constexpr int vehicle_jeep_gun = 24;
    static constexpr int vehicle_jeep_pod = 25;
    static constexpr int vehicle_hk_first = 20;
    static constexpr int vehicle_hk_last = 23;

    /// How far from the server's place of `id` its shot may leave: what it
    /// may travel in a burst, the margin, the slack.
    float fire_reach(int id) const;

    /// A record `id` can fire: any on-foot weapon, or its vehicle's guns (the
    /// HK's second barrel and pod too).
    bool fireable(int id, int weapon) const;

    DmPlayer* add(int id, std::string name, DmClass cls, bool bot,
                  int avatar);
    std::string unique_name(const std::string& name,
                            const std::string& fallback) const;
    bool name_taken(std::string_view name) const;

    retroeng::net::TokenBucket& bucket(int id, DmProtocol::Limit kind);

    /// Where `id`'s pose at `pos` may put it: the pose itself within the
    /// budget, else as far towards it as the budget goes; nullopt to drop it.
    std::optional<Vec3> travel(int id, const Vec3& pos);
    TravelGuard& travel_of(int id);

    /// The server put the body somewhere new (a spawn): the budget starts
    /// afresh there, and far poses in the next moment are stale ones.
    void teleported(int id);

    void score(DmPlayer* player, int points);
    void kill(int victim, int killer, int weapon);

    /// The hull wears 1:1 (0x13114a). At zero the vehicle blows up and stays a
    /// wreck for the round (DOS never clears the destroyed bit 8 and has no
    /// vehicle respawn); the driver is put out alive where it stood, as DOS
    /// forces the exit.
    void wear_hull(DmVehicle& vehicle, float damage);
    void driver_gone(int id);
    static void park(DmVehicle& vehicle, const Vec3& at, float yaw,
                     bool whole);
    static float wrap_angle(float a);

    /// A random integer in [0, max).
    int next_int(int max);
    double next_double();

    DmSettings settings_;
    std::mt19937 rng_;

    std::map<int, DmPlayer> players_;
    std::map<int, DmPickup> pickups_;
    std::map<int, DmVehicle> vehicles_;
    std::map<int, double> respawn_at_;
    std::map<int, double> pickup_respawn_at_;
    std::map<int, double> died_at_;
    std::set<int> level_ready_;
    std::map<int, std::pair<DmClass, int>> pending_class_;
    std::map<int, std::vector<retroeng::net::TokenBucket>> buckets_;
    std::map<int, TravelGuard> travel_;
    std::vector<int> due_;
    std::vector<DmSpawn> spawns_;

    int next_pickup_key_ = 1;
    int bot_seq_ = 0;
    int time_sent_ = -1;
    int poses_clamped_ = 0;
    int poses_dropped_ = 0;

    double now_ = 0.0;
    double time_left_ = 0.0;
    bool match_running_ = true;
};

}  // namespace skynet::net
