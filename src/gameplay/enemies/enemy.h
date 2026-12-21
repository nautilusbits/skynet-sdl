#pragma once

// Port of SkyNet.Game/Enemies/Enemy.cs: one robot, the DOS type data (the
// enemy table) driving its families (walkers 7, hovers and chasers 6, flyers 9,
// tanks 13, turret segments 2/8, script-only machines 10, dormant traps 12)
// through its AIS script. Ported from the Godot port's enemy.gd; the per-family
// slope, step and drop limits are that port's, not DOS's. World axes: Y up, yaw
// 0 faces -Z (DOS +Z), forward = (-sin yaw, 0, -cos yaw).
//
// The level's robot set (Robots) supplies the world, the AIS data, the model
// cache, the shared generator, the difficulty and the events (sounds, hits,
// shots, the death act and EnemyKill). EnemyContext is that seam, so one robot
// can be built and ticked without the whole level.

#include <cstdint>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "retroeng/core/math.h"
#include "retroeng/core/sim_random.h"
#include "retroeng/physics/collision_world.h"
#include "retroeng/physics/primitives.h"
#include "formats/ais_data.h"
#include "formats/map_file.h"
#include "gameplay/enemies/ais_brain.h"
#include "gameplay/enemies/difficulty.h"
#include "gameplay/enemies/enemy_models.h"
#include "gameplay/enemies/enemy_part.h"
#include "gameplay/enemies/player_trail.h"
#include "gameplay/enemies/robot_ai.h"
#include "gameplay/enemies/robot_id.h"
#include "world/navigation/nav_agent.h"
#include "gameplay/weapons/damage.h"

namespace skynet::navigation {
class NavQuery;
}

namespace skynet::enemies {

class Enemy;
class RobotNav;

/// An IMPROVED robot's alertness (RobotMemory::alert).
enum class RobotAlert : std::uint8_t {
    /// Patrols round its post: short legs, pauses with a look round.
    Idle,
    /// Heard something or was alerted: turns to it and holds.
    Suspicious,
    /// Goes to the spot it heard or was alerted to.
    Investigate,
    /// Sees the soldier: DOS's script fights him.
    Combat,
    /// Lost him or found nothing: looks round the known spot, then gives up.
    Search,
    /// Gave up: back to its post, then idle.
    Return,
};

/// What a save keeps of an IMPROVED robot's search (RobotMemory::search,
/// format 15): where it last saw him and his way then, the way it searches
/// along, the leads taken, its order among the searchers of that spot, the
/// time left to reach the lead.
struct RobotSearch {
    retroeng::Vec3 seen_at{};
    retroeng::Vec3 seen_vel{};
    retroeng::Vec3 way{};
    int lead = 0;
    int slot = 0;
    float lead_t = 0.0f;

    bool operator==(const RobotSearch& o) const {
        return seen_at == o.seen_at && seen_vel == o.seen_vel && way == o.way &&
               lead == o.lead && slot == o.slot && lead_t == o.lead_t;
    }
};

/// What a save keeps of an IMPROVED robot's fight (RobotMemory::combat,
/// format 14).
struct RobotCombat {
    bool contact = false;
    float lost_t = 0.0f;
    float react_t = 0.0f;
    /// Unused since the aim error went (kept: the saves' layout), as are
    /// last_feet and target_vel.
    float aim_err = 0.1f;
    retroeng::Vec3 aim_dir{0.0f, 0.0f, -1.0f};
    retroeng::Vec3 last_feet{};
    retroeng::Vec3 target_vel{};
    bool token = false;
    float token_t = 0.0f;
    int token_shots = 0;
    float token_rest = 0.0f;
    std::optional<retroeng::Vec3> cover;
    float cover_t = 0.0f;
    bool cover_held = false;
    float cover_rest = 0.0f;
    int cover_try = 0;
    int strafe = 1;
    float strafe_t = 0.0f;
    std::optional<retroeng::Vec3> flank;
    int flank_side = 1;
    float stale_t = 0.0f;

    bool operator==(const RobotCombat& o) const {
        return contact == o.contact && lost_t == o.lost_t &&
               react_t == o.react_t && aim_err == o.aim_err &&
               aim_dir == o.aim_dir && last_feet == o.last_feet &&
               target_vel == o.target_vel && token == o.token &&
               token_t == o.token_t && token_shots == o.token_shots &&
               token_rest == o.token_rest && cover == o.cover &&
               cover_t == o.cover_t && cover_held == o.cover_held &&
               cover_rest == o.cover_rest && cover_try == o.cover_try &&
               strafe == o.strafe && strafe_t == o.strafe_t &&
               flank == o.flank && flank_side == o.flank_side &&
               stale_t == o.stale_t;
    }
};

/// What IMPROVED remembers of the soldier and its own moves
/// (RobotSnapshot::memory): the last sighting and its timer, the search, the
/// wander, the back-off and its generator's state.
struct RobotMemory {
    std::optional<retroeng::Vec3> last_seen;
    float memory_t = 0.0f;
    bool searching = false;
    retroeng::Vec3 search_spot{};
    float search_t = 0.0f;
    retroeng::Vec3 wander_target{};
    float wander_t = 0.0f;
    float back_off_t = 0.0f;
    float back_off_yaw = 0.0f;
    std::uint64_t rng = 0;
    /// The alert state and its timer (format 13; older: idle).
    RobotAlert alert = RobotAlert::Idle;
    float alert_t = 0.0f;
    /// The post it patrols round and returns to (none: where it was placed).
    std::optional<retroeng::Vec3> post;
    /// The spot it investigates or searches round.
    retroeng::Vec3 spot{};
    /// The fight: reaction, aim, token, cover (format 14; older: none, a new
    /// acquire).
    std::optional<RobotCombat> combat;
    /// The search's leads (format 15; older: his way unknown).
    std::optional<RobotSearch> search;

    bool operator==(const RobotMemory& other) const {
        return last_seen == other.last_seen && memory_t == other.memory_t &&
               searching == other.searching &&
               search_spot == other.search_spot &&
               search_t == other.search_t &&
               wander_target == other.wander_target &&
               wander_t == other.wander_t && back_off_t == other.back_off_t &&
               back_off_yaw == other.back_off_yaw && rng == other.rng &&
               alert == other.alert && alert_t == other.alert_t &&
               post == other.post && spot == other.spot &&
               combat == other.combat && search == other.search;
    }
};

/// What an IMPROVED robot hears (Robots::noise); never the soldier's steps.
enum class NoiseKind {
    /// The soldier's gun, or where his bolt struck.
    Shot,
    /// A robot's gun.
    RobotShot,
    /// An explosion: a shell, a grenade, a robot going up.
    Blast,
};

/// What a save keeps of one robot (Enemy::snapshot): which one it is (its
/// marker or spawn sprite), where it stands, its hit points and its life.
struct RobotSnapshot {
    int marker_offset = -1;
    int spawn_source = -1;
    retroeng::Vec3 position{};
    float yaw = 0.0f;
    float hp = 0.0f;
    bool dead = false;
    bool hidden = false;
    float dormant_distance = 0.0f;
    int death_act = 0;
    bool init_done = false;
    bool alert = false;
    int sense_count = 0;
    bool perceived = false;
    /// Every segment's hit points, root first in the segments' depth-first
    /// order (issue #58); empty: every segment whole (and so a save from
    /// before).
    std::optional<std::vector<float>> parts;
    /// The shot-off segments, a bit each in that order.
    std::uint64_t gone = 0;
    /// Every segment's own look in that order, the root's 0 (its are the
    /// fields above): counter 0..3, bit 2 the last answer, bit 3 a pending
    /// alert, bit 4 a swapped muzzle. Empty: none kept.
    std::optional<std::vector<std::uint8_t>> senses;
    /// A hover's point on the soldier's trail (0 none) and the stamp it read
    /// there.
    int node = 0;
    int node_stamp = 0;
    /// IMPROVED's memory and its own stream; none: none kept (a save from
    /// before format 12).
    std::optional<RobotMemory> memory;

    bool operator==(const RobotSnapshot& other) const {
        return marker_offset == other.marker_offset &&
               spawn_source == other.spawn_source &&
               position == other.position && yaw == other.yaw &&
               hp == other.hp && dead == other.dead &&
               hidden == other.hidden &&
               dormant_distance == other.dormant_distance &&
               death_act == other.death_act &&
               init_done == other.init_done && alert == other.alert &&
               sense_count == other.sense_count &&
               perceived == other.perceived && parts == other.parts &&
               gone == other.gone && senses == other.senses &&
               node == other.node && node_stamp == other.node_stamp &&
               memory == other.memory;
    }
};

/// A robot's act on death: the marker's act byte, its file offset and the
/// robot.
struct RobotActEvent {
    int act = 0;
    int marker_offset = -1;
    Enemy* robot = nullptr;
};

/// The level's robot set as one robot sees it (Robots in the C# game): the
/// data and models, the world, the shared generator, the difficulty, and where
/// its sounds, shots, hits and death go. The owner keeps every object alive
/// while a robot built on it lives.
class EnemyContext {
public:
    virtual ~EnemyContext() = default;

    virtual const formats::AisData& ais() const = 0;
    virtual EnemyModels& models() = 0;
    virtual retroeng::physics::CollisionWorld& world() = 0;
    /// The simulation's generator (the session's: every robot, its brain and
    /// its wreckage draw from it).
    virtual retroeng::SimRandom& rng() = 0;
    virtual const Difficulty& difficulty() const = 0;
    /// ROBOT AI: DOS's movement (Classic) or the Improved one.
    virtual RobotAi ai() const = 0;
    /// No robot fires (verifier runs).
    virtual bool hold_fire() const = 0;
    /// Each new actor's perception counter, dealt round-robin 1, 2, 3, 0, ...
    virtual int next_sense_phase() = 0;
    /// Every robot of the level, in build order (Improved AI spacing and
    /// obstacle checks).
    virtual const std::vector<std::unique_ptr<Enemy>>& all() const = 0;
    /// The walkers' nav meshes of this map (ROBOT AI IMPROVED); null when none
    /// was baked (CLASSIC never bakes one).
    virtual const RobotNav* nav() const { return nullptr; }

    virtual void sound(int id, const retroeng::Vec3& at,
                       AisSoundSource source) = 0;
    virtual void hit_sound(const retroeng::Vec3& at) = 0;
    virtual void hurt_player(float points, DamageKind kind,
                             const retroeng::Vec3& at) = 0;
    virtual void shoot(Enemy& robot, int ammo_type, const retroeng::Vec3& muzzle,
                       const retroeng::Vec3& dir, float speed) = 0;
    /// The bomber lets ammo `ammo_type` go at `at` (0x122f64 from 0x13cfe8):
    /// Enemy::bomb_speed down, falling Enemy::bomb_fall. By default a shot
    /// straight down.
    virtual void bomb(Enemy& robot, int ammo_type, const retroeng::Vec3& at);
    /// The radial blast of ammo `ammo_type` (its strength S, Blast); 0: none.
    virtual float blast_strength(int ammo_type) const;
    virtual void raise_death_act(int act, int marker, Enemy& robot) = 0;
    /// EnemyKill ran (the wreck parts, the blasts); true for a trap's bang.
    virtual void destroyed(Enemy& robot, bool trap) = 0;

protected:
    /// SplitMix64's finaliser: neighbouring indices give unrelated seeds.
    static std::uint64_t mix(std::uint64_t x);

public:

    /// A DOS frame began this tick: robots roll their fire once a frame
    /// (0x13c17a). Without a clock every tick is one.
    virtual bool frame_due() const { return true; }
    /// Where the soldier went: the hovers follow it out of sight (0x137545).
    /// None kept: an empty trail.
    virtual const PlayerTrail& trail() const;
    /// IMPROVED's own stream for the robot built next, so its draws never
    /// shift rng() (CLASSIC's runs stay DOS's).
    virtual retroeng::SimRandom new_improved_rng();
    /// The nearest noise since `seq` heard at `ear` (half reach through the
    /// level); `seq` moves past them all. None by default.
    virtual bool heard(const retroeng::Vec3& ear, int& seq,
                       retroeng::Vec3& at) const;
    /// `from` entered combat: the roaming robots round it investigate its
    /// spot (not the soldier's live place).
    virtual void alarm(const Enemy& from);
    /// `victim` was hit: the roaming robots near or watching it go for his
    /// shot's origin at once. None by default.
    virtual void witness(const Enemy& victim);
    /// The robots' own clock (seconds run); 0 without one.
    virtual double clock() const { return 0.0; }
    /// The soldier's eye over his feet (DOS 0x38de5: crouched, seated).
    virtual float player_eye() const { return 75.0f; }
    /// The map is outdoors (MAP +0x2344 = 1): a hover keeps under its
    /// ceiling.
    virtual bool outdoor() const { return false; }
    /// A dormant robot woke as the soldier came in reach (state 12,
    /// 0x14305e): its teleport-in.
    virtual void woke(Enemy& robot, const retroeng::Vec3& player) {
        (void)robot;
        (void)player;
    }
    /// A segment other than the root ran out of hit points: EnemyKill takes
    /// it and its children off (0x129f30).
    virtual void part_destroyed(Enemy& robot, EnemyPart& part) {
        (void)robot;
        (void)part;
    }
};

/// One robot.
class Enemy : public Damageable {
public:
    /// DOS perception cap (FUN_0013c4da: < 0x7d1).
    static constexpr float perception_range = 2000.0f;
    /// Where the robots aim and look: this high above the soldier's feet.
    static constexpr float aim_height = 60.0f;
    static constexpr float eye_height = 60.0f;
    static constexpr float flyer_sink_speed = 250.0f;
    static constexpr float flyer_climb_speed = 300.0f;
    static constexpr float flyer_min_alt = 250.0f;
    static constexpr float flyer_lookahead = 400.0f;
    static constexpr float slope_terminator = 0.79f;
    static constexpr float slope_other = 0.47f;
    static constexpr float step_terminator = 40.0f;
    static constexpr float step_other = 20.0f;
    static constexpr float max_drop_terminator = 96.0f;
    static constexpr float max_drop_other = 60.0f;
    static constexpr float sink_recover = 110.0f;
    static constexpr float kamikaze_reach = 40.0f;
    static constexpr float machine_margin = 60.0f;
    static constexpr float machine_hit_damage = 4.0f;
    /// The rotor/engine strip rate of a type without an animation block.
    static constexpr float strip_fps = 12.0f;
    static constexpr float default_turn = 2.6f;
    /// A turret's rest pose: DOS aims it at (x, y - 200, z - 300), a world
    /// offset.
    static constexpr float turret_rest_x = 0.0f;
    static constexpr float turret_rest_y = 200.0f;
    static constexpr float turret_rest_z = 300.0f;
    static constexpr float hit_margin = 1.18f;
    static constexpr float hit_min = 45.0f;
    /// The death blast (EnemyKill 0x129a28, 75 for every robot) strikes this
    /// long after.
    static constexpr float death_blast_delay = 0.375f;
    /// A bomb's start down and fall (0x2c914, 0x2c920: 16.16 units/s, /s^2).
    static constexpr float bomb_speed = 50.0f;
    static constexpr float bomb_fall = 392.0f;
    static constexpr int death_blast = 75;
    static constexpr int death_blast_pad = 40;
    static constexpr int death_blast_min = 37;
    static constexpr int death_effect_bank = 358;
    /// A dormant robot's teleport-in sound (0x26).
    static constexpr int trap_sound = formats::AisData::trap_sound;
    /// A dormant robot's teleport-in effect (TEXTURE.367).
    static constexpr int trap_effect_bank = formats::AisData::trap_effect_bank;

    Enemy(EnemyContext& ctx, int type, const retroeng::Vec3& position,
          float yaw, int marker_offset = -1);
    ~Enemy() override;

    Enemy(const Enemy&) = delete;
    Enemy& operator=(const Enemy&) = delete;
    Enemy(Enemy&&) = delete;
    Enemy& operator=(Enemy&&) = delete;

    int type_index() const { return type_index_; }
    /// Never reused (the frame-build thread's name for this robot).
    RobotId serial() const { return serial_; }
    const formats::EnemyType* type() const { return type_; }
    std::string name() const;
    int state() const { return type_ != nullptr ? type_->state : 0; }
    EnemyPart& root() { return *root_; }
    const EnemyPart& root() const { return *root_; }
    AisBrain* brain() { return brain_.get(); }
    const AisBrain* brain() const { return brain_.get(); }
    const std::vector<EnemyPart*>& turrets() const { return turrets_; }
    const std::vector<EnemyPart*>& machines() const { return machines_; }
    /// root().walk() made once: the root first, then every segment depth
    /// first (the order a save keeps them in).
    const std::vector<EnemyPart*>& segments() const { return segments_; }

    retroeng::Vec3 position() const { return position_; }
    void set_position(const retroeng::Vec3& position) {
        position_ = position;
    }
    /// Radians; 0 faces -Z.
    float yaw() const { return yaw_; }
    void set_yaw(float yaw) { yaw_ = yaw; }
    /// The root segment's hit points: only they kill the whole robot.
    float hp() const { return root_->hp; }
    float max_hp() const { return max_hp_; }
    float move_speed() const { return move_speed_; }
    float turn_rate() const { return turn_rate_; }
    /// How far the feet hang below the origin (<= 0).
    float foot_offset() const { return foot_offset_; }
    bool is_stationary() const { return is_stationary_; }

    // ---- ROBOT AI IMPROVED's paths (Enemy.Nav.cs) --------------------------

    // ---- render interpolation (Interpolation.cs) ---------------------------

    /// The root's place and yaw at the previous tick's end; never simulated.
    const retroeng::Vec3& previous_position() const {
        return previous_position_;
    }
    float previous_yaw() const { return previous_yaw_; }

    /// A tick's start: the pose now becomes the one the frames glide from.
    void keep_pose() {
        previous_position_ = position_;
        previous_yaw_ = yaw_;
        previous_bob_ = bob_;
    }

    /// The root's world transform between the last two ticks (alpha 1: the
    /// root's own).
    retroeng::Mat4 drawn_root(float alpha) const;

    /// The body its nav mesh is baked for (nav_agents); null for a robot that
    /// does not path-find: flyers, hovers, turrets, path vehicles.
    const navigation::NavAgent* nav_body() const;

    /// The corners still ahead (the debug view); empty when not on a path.
    std::vector<retroeng::Vec3> nav_path() const;
    bool is_flying() const { return is_flying_; }
    bool is_passive() const { return is_passive_; }
    bool dead() const { return dead_; }
    /// Built hidden at an 0xF3 spawn sprite until its chain fires.
    bool hidden() const { return hidden_; }
    /// A path vehicle (state 11): driven by the behaviour, no AI, no shooting.
    bool on_path() const { return on_path_; }
    void set_on_path(bool on_path) { on_path_ = on_path; }
    /// Hit points 0 on a path vehicle: ObjHit does nothing below 1 HP.
    bool indestructible() const { return indestructible_; }
    void set_indestructible(bool indestructible) {
        indestructible_ = indestructible;
    }
    /// > 0: a dormant trap that goes off when the soldier comes this close.
    /// Dormant (marker sub+2): unseen and untouchable until then, when it
    /// teleports in (state 12, 0x14305e).
    float dormant_distance() const { return dormant_distance_; }
    /// The start marker's file offset (-1 none).
    int marker_offset() const { return marker_offset_; }
    /// The act the marker hands its actor (sub+4) and the state bits (sub+5):
    /// bit 2 runs it on death. 0 = none; 0xFF once spent.
    int death_act() const { return death_act_; }
    void set_death_act(int act) { death_act_ = act; }
    int death_state() const { return death_state_; }
    void set_death_state(int state) { death_state_ = state; }
    /// The source sprite of an 0xF3 spawn (-1 none).
    int spawn_source() const { return spawn_source_; }
    void set_spawn_source(int source) { spawn_source_ = source; }
    /// Whether the player was perceived on the last tick.
    bool sees() const { return sees_; }

    /// The perception counter (DOS actor +0x24): the robot looks when it
    /// reaches 0.
    int sense_count() const { return sense_count_; }
    /// The last perception answer (DOS flag 0x100), held between looks.
    bool perceived() const { return perceived_; }
    /// A hit's alert bit (0x8000) not yet spent by a look.
    bool alerted() const { return alert_; }
    /// Its alertness (tests, the session hash).
    RobotAlert alertness() const { return alert_state_; }
    /// Robots within this of one entering combat are alerted (units).
    static constexpr float alarm_radius = 800.0f;
    /// A robot this near one hit, or seeing it this far off, is a witness
    /// (units).
    static constexpr float witness_near = 600.0f;
    static constexpr float witness_sight = 1500.0f;
    /// His shot striking this near a robot is a shot at it (units).
    static constexpr float near_miss = 300.0f;
    /// Saw a robot hit (or his shot struck near it): it goes at once, with no
    /// hold, for `origin`, where he shot from (not where he goes after).
    void witnessed(const retroeng::Vec3& origin);
    /// `p` in its cone with a clear line: it watches the spot.
    bool watches(const retroeng::Vec3& p);
    /// Told of `spot` (a noise, a neighbour's alarm, Robots::alarm): it turns
    /// to it, then goes there; one already on its way just takes the new
    /// spot.
    void alarmed(const retroeng::Vec3& spot);
    // ---- IMPROVED combat: the tokens Robots deals, and tests' views.
    /// Holds an attack token.
    bool holds_token() const { return token_; }
    /// On its way to or holding cover.
    bool in_cover() const { return cover_.has_value(); }
    /// Asks for a token: in contact and reacted, rested, not hiding, ticked
    /// lately.
    bool wants_token();
    /// Keeps its token: in contact, not hiding, ticked lately.
    bool keeps_token() const;
    /// Its burst is over: the token goes to one waiting, if any.
    bool burst_over() const;
    /// A tick passed (Robots, before the robots run).
    void age_combat(float dt);
    /// Tests: the next tick searches for cover from scratch.
    void seek_cover_now();
    void take_token();
    /// A fixed gun shot from beyond its range: Robots ticks it outside its
    /// window too.
    bool awaits_shooter() const;
    /// The token goes back; it rests before asking again.
    void drop_token();
    /// The own IMPROVED stream's state, for the session hash.
    std::uint64_t improved_rng_state() const { return improved_rng_.state(); }
    bool blocked() const { return blocked_; }
    /// The body box (centre, half-size) about the origin at yaw 0, all
    /// segments included.
    retroeng::Vec3 bounds_centre() const { return bounds_centre_; }
    float body_height() const { return body_height_; }
    float body_size() const { return body_size_; }
    /// Counted shots fired (tests and logs).
    int shots_fired() const { return shots_fired_; }
    /// Improved AI: times the robot found itself stuck and backed off (tests
    /// and logs).
    int unstuck() const { return unstuck_; }

    retroeng::Vec3 centre() const override;
    float radius() const override { return radius_; }
    /// Drawn and struck: a dormant robot is neither (0x136dee, 0x13aa1e).
    bool alive() const override {
        return !dead_ && !hidden_ && dormant_distance_ <= 0.0f;
    }
    /// A blast pads its distance with the root model's radius (.3D +0x0C;
    /// RAPTOR 57.5) and measures it to the origin (FUN_00124886).
    float blast_pad() const override {
        return EnemyPart::model_radius(root_->model);
    }
    retroeng::Vec3 blast_origin() const override { return position_; }
    retroeng::Vec3 forward() const;

    /// Places every segment in the world from the root's position and yaw.
    void update_transforms();

    /// The first tick's placement: a walker's feet put on the floor (once; an
    /// editor shows the robots so, without ticking them).
    void settle();

    // ---------------------------------------------------------------- lifecycle

    /// Marks the actor as a dormant trap (marker sub+2, 0x143000).
    void make_dormant(float distance);
    void hide_until_spawned();
    /// Gone already (destroyed on an earlier visit): dead, quietly. True when
    /// it was alive.
    bool retire();
    /// The 0xF3 sprite's chain fired: the robot steps out.
    bool spawn_in();

    /// What a save keeps of this robot; the brain and the turrets' aim start
    /// again on load.
    RobotSnapshot snapshot() const;
    /// Puts a snapshot back; true when the robot was alive and is now dead.
    bool restore(const RobotSnapshot& snapshot);

    // ---------------------------------------------------------------- the tick

    /// One AI tick of `dt` seconds against the soldier at `player` (feet;
    /// empty: none).
    void tick(float dt, const std::optional<retroeng::Vec3>& player);

    /// The DOS 11-bit angle of a flat direction (0 = -Z, the actor's yaw
    /// frame).
    static int dos_angle(const retroeng::Vec3& dir);
    /// What the DOS handler perceives (FUN_0013c4da).
    AisSenses sense(const std::optional<retroeng::Vec3>& player);
    /// FUN_0014d794: the largest axis plus a quarter of each of the other two.
    static float dos_distance(const retroeng::Vec3& d);
    /// No level geometry between the actor's eye and the soldier's.
    bool line_of_sight(const retroeng::Vec3& player_feet);
    /// Highest surface under `at`; its own Y when none.
    float surface_at(const retroeng::Vec3& at);
    /// Puts the feet on the floor below (one step up, one ledge down).
    bool snap_to_ground(bool init);

    /// No fire parameters of its own and no armed segment: a flying mine.
    bool is_kamikaze();

    // ---------------------------------------------------------------- damage

    void take_damage(const Damage& damage) override;
    /// ObjHit (0x139819) on one segment's record: its own hit points alone,
    /// none below 1; at zero EnemyKill takes it and its children off
    /// (EnemyContext::part_destroyed), the robot fights on. The root's is
    /// take_damage: it alone kills the robot.
    void hit(EnemyPart& part, const Damage& damage);
    /// The shot-off segments, a bit each in segments()' order.
    std::uint64_t gone_bits() const;
    /// Marks the segments of `bits` shot off, without a part or a bang.
    void shoot_off(std::uint64_t bits);
    /// EnemyKill: instant explosion, the act on death, the death blast 0.375 s
    /// later.
    void die();
    /// A flying mine: ObjHit on itself (the bang 0x26), then the ordinary
    /// death blast.
    void detonate();
    /// The death blast's points at distance `d` (DOS fixed point; 0: none);
    /// `pad`: the soldier's 40, a robot's model radius (FUN_00124886).
    static int death_blast_damage(float d, float pad = death_blast_pad);

    /// Ground speed of a walker, measured from its walk cycle's root motion:
    /// DOS moves state-7 actors by the model's planted foot.
    static float walk_speed_of(const std::string& name);

private:
    void add_segments(EnemyPart& parent, int depth);
    void fit_bounds();
    static int clamp_frame(const EnemyPart& part, int frame);

    void cycle_strip(int frames, float dt);
    bool perceive(const retroeng::Vec3& player);
    /// FUN_00137965 on the root's own actor: the soldier within its engage
    /// range (dw8).
    bool in_engage_range(const retroeng::Vec3& feet);
    void move(float dt, const AisSenses& senses,
              const retroeng::Vec3& player);
    /// Whether a CLASSIC walker steps this tick.
    enum class WalkerGait { Stand, Follow };
    WalkerGait walker_goal(bool see, const retroeng::Vec3& player,
                           retroeng::Vec3& target);
    /// Whether the brain steps its animation this tick.
    AnimStep anim_step(bool see,
                       const std::optional<retroeng::Vec3>& player) const;
    void trail_blocked();
    /// How a CLASSIC walker's step went (0x13b35e's move codes 4 and 5).
    enum class WalkerStep { Free, Slid };
    void trail_moved(WalkerStep how);
    bool walker_slide(const retroeng::Vec3& step);
    /// A segment cast: the first surface from `from` to `to`.
    bool cast(const retroeng::Vec3& from, const retroeng::Vec3& to,
              retroeng::physics::Hit& hit);
    bool path_blocked(const retroeng::Vec3& step);
    /// A drop deeper than the type's limit drop_look_ ahead.
    bool drop_ahead(const retroeng::Vec3& fwd);
    /// A floor in a step's reach of the feet under `at`.
    bool floor_at(const retroeng::Vec3& at);
    bool too_steep(const retroeng::Vec3& fwd);

    // ------------------------------------------------------------ Improved AI
    static retroeng::Vec3 flat(const retroeng::Vec3& v);
    static retroeng::Vec3 heading(float yaw);
    static float yaw_of(const retroeng::Vec3& flat_to);
    static float rad(float degrees);
    /// What a save keeps of IMPROVED (RobotSnapshot::memory).
    RobotMemory save_memory() const;
    /// A saved memory put back; none (an older save): nothing remembered,
    /// the stream kept.
    void load_memory(const std::optional<RobotMemory>& memory);
    /// The robot's half width on the ground, for keeping apart.
    float spacing() const;
    // ------------------------------------------------ Improved alert states
    /// Moves on its own: a walker, hover, HK or tank (not a turret).
    bool roams() const;
    /// The soldier at `p` inside the view cone; always outside IMPROVED, for
    /// a fixed robot, and in combat (no flicker while it tracks him).
    bool in_cone(const retroeng::Vec3& p);
    void remember(float dt, const AisSenses& senses,
                  const std::optional<retroeng::Vec3>& player);
    void enter(RobotAlert state, float time);
    /// A hit on it: under IMPROVED the robots round it witness it.
    void witness_hit();
    /// A look that sees him: his flat way since the last one.
    void seen_way(float dt, const retroeng::Vec3& p);
    /// A search of `spot`, then on along `way` (flat; none: its facing).
    void start_search(const retroeng::Vec3& spot, const retroeng::Vec3& way);
    /// The others already searching round `spot`: its order among them.
    int searchers(const retroeng::Vec3& spot) const;
    std::optional<retroeng::Vec3> next_lead();
    std::optional<retroeng::Vec3> lead(const retroeng::Vec3& from,
                                       const retroeng::Vec3& dir, float reach,
                                       float side);
    std::optional<retroeng::Vec3> lead_along(const retroeng::Vec3& from,
                                             const retroeng::Vec3& dir,
                                             float reach);
    std::optional<retroeng::Vec3> mesh_lead(navigation::NavQuery& nav,
                                            const retroeng::Vec3& from,
                                            const retroeng::Vec3& want,
                                            float reach);
    static retroeng::Vec3 turn(const retroeng::Vec3& dir, float degrees);
    void load_search(const std::optional<RobotSearch>& search);
    retroeng::Vec3 goal(float dt);
    void face_spot();
    retroeng::Vec3 search(float dt);
    retroeng::Vec3 patrol(float dt);
    retroeng::Vec3 patrol_spot();

    // ------------------------------------------------ Improved combat
    /// Whether the robot perceives the soldier (the combat helpers' input).
    enum class Sight { Unseen, Seen };
    static Sight sight_of(bool see) { return see ? Sight::Seen : Sight::Unseen; }
    /// The fighting kinds, for the styles table.
    enum class CombatKind { Walker, Terminator, Hover, Hk, Tank, Turret };
    /// A robot not ticked for this long (s) gives its token back.
    static constexpr float stale_time = 0.5f;
    /// Ground robots this wide (half, flat units) or less are small.
    static constexpr float small_spacing = 45.0f;
    CombatKind kind() const;
    float reaction() const;
    /// Fires only with a token: a roaming robot with a gun.
    bool needs_token();
    /// May break his line of sight when hurt: a small walker or a drone.
    bool can_cover();
    /// Without a token, in sight: it repositions instead of closing in.
    bool waits(Sight sight);
    /// A turret segment perceived him on its last look.
    bool gun_sees() const;
    void update_combat(float dt, const AisSenses& senses,
                       const retroeng::Vec3& feet);
    void acquire();
    /// The first part with a gun, whole; null: none.
    const EnemyPart* gun() const;
    void track(float dt, const retroeng::Vec3& feet);
    float aim_turn() const;
    bool ready(const retroeng::Vec3& aim);
    bool fresh() const;
    retroeng::Vec3 flank(const retroeng::Vec3& player, float near);
    retroeng::Vec3 strafe(float dt, Sight sight);
    void update_cover(float dt, const retroeng::Vec3& feet);
    std::optional<retroeng::Vec3> cover_at(int i, const retroeng::Vec3& feet);
    std::optional<retroeng::Vec3> way_to(const retroeng::Vec3& dir, float reach);
    /// long_blocked with its own reach (clear_ kept).
    bool blocked_for(const retroeng::Vec3& dir, float reach);
    RobotCombat save_combat() const;
    void load_combat(const std::optional<RobotCombat>& combat);
    /// A flyer's look-ahead: a homing mine or a hover going to cover along
    /// its way, others along their facing.
    retroeng::Vec3 probe(Sight sight, const retroeng::Vec3& player);
    /// A hover (6) on its way to cover.
    bool hiding() const { return state() == 6 && cover_.has_value(); }
    /// A flyer's flat heading: a hover straight to its cover, else mine_way.
    retroeng::Vec3 fly_way(Sight sight, const retroeng::Vec3& player);
    /// How far it may rise (up to `rise`) and keep its eye under a ceiling.
    float headroom(float rise);
    /// Next to the soldier, where DOS walks in place: a spot further out and
    /// round him, kept until reached (then the other side next time).
    retroeng::Vec3 side_step(const retroeng::Vec3& player, float near);
    void move_improved(float dt, const AisSenses& senses,
                       const retroeng::Vec3& player);
    /// How a walker's step is steered.
    enum class WalkMode {
        /// To a goal: nav path, obstacle following, backing off when stuck.
        Route,
        /// The soldier seen in weapon range, cut off on the mesh: face him
        /// and close straight in; a blocked step stands (and fires) instead
        /// of walking round (#23).
        Engage,
    };
    /// A ground robot's step. Blocked on the way to its goal, it follows the
    /// obstacle (a wall, a ledge, a prop, another robot) with it on one side,
    /// until the goal's way is clear again from a spot nearer than where it
    /// met it (the "bug" walk):
    ///
    ///   goal <---------+            met the wall at M; follows it round the
    ///        ###########  M <- R    end; leaves it once the goal is clear
    ///                               and nearer than from M
    ///
    /// The goal's way counts as clear when nothing stands in it for clear_
    /// units (on a nav path: up to its next corner).
    void walk(float dt, float goal_yaw, float goal_dist, float speed,
              WalkMode mode);
    /// The step's ground_blocked, its level rays reused for a few ticks
    /// while the way was clear (robots are checked every tick).
    bool step_blocked(const retroeng::Vec3& dir, float length);

    /// What a walker does on its way to a goal.
    enum class NavStep {
        /// No mesh, off it or no path: straight at the goal.
        Straight,
        /// Toward the path's next corner.
        Corner,
        /// At the end of a partial path (the goal is cut off): stand there.
        Hold,
    };

    /// The way to `goal`: `corner` the path's next corner, `left` the way
    /// still to go along it.
    NavStep steer(const retroeng::Vec3& goal, float dt,
                  retroeng::Vec3& corner, float& left);
    /// A new path from `feet`; none when the start snaps too far (off the
    /// mesh).
    void plan(navigation::NavQuery& nav, const navigation::NavAgent& body,
              const retroeng::Vec3& feet, const retroeng::Vec3& goal);
    /// Farther than off_path from the leg being walked.
    bool off_leg(const retroeng::Vec3& feet) const;
    /// The timer's re-plan is due: off the mesh (no corners), or a goal that
    /// crept (under repath_moved). A goal that stayed put keeps its path; an
    /// unreachable one waits for the goal to move (its search walks the
    /// whole region, ~10 ms).
    bool stale(const retroeng::Vec3& old, const retroeng::Vec3& goal) const;
    /// The way along the obstacle: from the facing, the turn back toward the
    /// obstacle first (hugging it), then straight on, then away from it, then
    /// back.
    float follow_heading();
    /// How far out the shoulder probes run: about the body's edge; on a nav
    /// path no wider than the mesh's body.
    float shoulder() const;
    /// A step of `length` along `dir` meets a wall or prop (three rays: the
    /// middle and both shoulders), a step too high or steep, a drop, or a
    /// robot.
    bool ground_blocked(const retroeng::Vec3& dir, float length);
    /// A wall at knee or eye height within clear_ along `dir`.
    bool long_blocked(const retroeng::Vec3& dir);
    /// Another robot stands in the way within one step and both spacings.
    bool robot_ahead(const retroeng::Vec3& dir, float length);
    /// Stuck: a second of trying, facing its way, with almost no ground
    /// covered (or stuck_long s of it whatever the facing: wedged, turning in
    /// place). It backs off the other way (a random half circle behind),
    /// follows walls on the other side next, and gives up a remembered spot it
    /// cannot reach (the search round the soldier takes over).
    void progress(float dt, bool trying, bool facing, float speed);
    /// Two ground robots closer than their spacings push this one out, up to
    /// its speed, where the floor allows.
    void keep_apart(float dt);
    /// The flyer's hull: spheres of the body's half height along its long
    /// axis and across, turned with the yaw (re-aimed when the yaw moved).
    const retroeng::physics::SphereBody& hull();
    /// The hull's sphere radius and centres about the body at yaw 0.
    void hull_layout();
    /// The hover's keep-apart reach: half its largest side.
    float fly_room() const;
    /// A hover that keeps apart: not an HK (state 9), not a mine.
    bool spreads();
    void fly_apart(float dt, const retroeng::physics::SphereBody& hull);
    /// The hull moved by `motion` from `from` meets the level.
    bool hull_hits(const retroeng::physics::SphereBody& hull,
                   const retroeng::Vec3& from,
                   const retroeng::Vec3& motion);
    void fly(float dt, float want_yaw, float speed, bool see,
             const retroeng::Vec3& player);
    /// A clear way round what lies ahead: a turn toward the goal's side first,
    /// the climb over it, then wider turns either side; held for avoid_time.
    void avoid(const retroeng::physics::SphereBody& hull, float want_yaw,
               float sign, float look, const retroeng::Vec3& player);
    /// The vertical step: DOS's altitude rules (move), raised to a climb's
    /// height.
    float lift(float dt, float speed, bool see,
               const retroeng::Vec3& player);
    /// Moves the hull by `motion`, sliding along what it meets; true when it
    /// met something.
    bool slide(const retroeng::physics::SphereBody& hull,
               retroeng::Vec3 motion);
    /// Nothing of the level between the robot's eye and the soldier, nor
    /// between the muzzle and the aim.
    bool clear_shot(const EnemyPart& part, const retroeng::Vec3& muzzle,
                    const retroeng::Vec3& aim,
                    const retroeng::Vec3& player);
    /// The gun's blast at `aim` would reach this robot or another, and it has
    /// a gun without one.
    bool hurts_robots(const formats::AisFire& fire,
                      const retroeng::Vec3& aim) const;
    bool floor_ray(const retroeng::Vec3& at, float top, float bottom,
                   bool floor_only, retroeng::physics::Hit& hit);
    /// DOS turret state 2 (FUN_00137965), once per tick: the head tracks the
    /// soldier while he is inside the engage range and perceived, and turns
    /// toward the turret rest otherwise; it keeps turning at its own rate and
    /// clamps onto the target, never sweeps; it fires only when engaged.
    void aim(EnemyPart& segment, float dt, bool see,
             const retroeng::Vec3& player);
    /// A machine segment: its script drives its frames; the posed claw hurts
    /// the soldier it touches (DOS 0x122854: 4 points per probe, no difficulty
    /// factor).
    void tick_machine(EnemyPart& segment, float dt, const AisSenses& senses,
                      const retroeng::Vec3& player);
    void try_fire(EnemyPart& part, const formats::AisFire& fire, float dt,
                  const retroeng::Vec3& player);
    /// 0x13c17a: rand & 0x3ff under `rate` x the difficulty's fire factor.
    bool fire_roll(int rate);
    /// The bomber's motion kind 4 (0x13cfe8), once a DOS frame.
    void drop_bomb(const retroeng::Vec3& feet);
    /// Raised once as the machine is destroyed, when its state byte has bit 2
    /// and it has an act.
    void fire_death_act();

    // ---- segments, tilt, bob, hovers (Enemy.cs since 1.1.0) ----------------
    /// The type's pitch and roll after its yaw (params 1 and 3); a hung gun
    /// (roll 1024) is upside down. 0x129a9d copies params 1-3 to the actor's
    /// pitch, yaw, roll, turned after the yaw as FUN_0014e100 does. The hung
    /// guns (h < 0: smltrrt 8/10/12/29, hvytrrt2 21, hvytrrt 22-24) carry roll
    /// 1024.
    static retroeng::Mat4 tilt(const formats::EnemyType* type);
    /// A hover's motion kind 1, the DOS bob (0x13cf19).
    void bob(float dt);
    /// A look counter runs out on this DOS frame: it counts frames, not
    /// ticks, so a look holds four of them (114 ms).
    /// CLASSIC Bearing: 3D to `eye`, on `flat_bearing`'s side.
    int bearing_3d(const retroeng::Vec3& eye, int flat_bearing) const;
    /// The script's clock: CLASSIC runs on DOS frames, IMPROVED at 12 Hz.
    ScriptClock clock() const;
    bool look_due(int count) const;
    /// CLASSIC walker or hover within dw6 of his eye: no sight test.
    bool keeps_sight(const retroeng::Vec3& feet) const;
    bool in_range(const EnemyPart& segment, const retroeng::Vec3& feet) const;
    /// The soldier's eye (DOS 0xd49b4): what a gun ranges, looks at and turns
    /// to.
    retroeng::Vec3 eye_of(const retroeng::Vec3& feet) const;
    /// No level geometry between a turret segment's eye (15 over its record)
    /// and the soldier's.
    bool gun_sight(const EnemyPart& segment, const retroeng::Vec3& feet);
    /// IMPROVED: a gun that does not see him yet keeps its aim on him: shot
    /// from beyond its range (the alert waits), or he was seen just now.
    bool watches_shooter(const EnemyPart& segment) const;
    /// A gun's alert not yet spent: it was hit beyond its range.
    bool alert_waits() const;
    /// A turret segment's own look (FUN_00137965 -> 0x13c4da on its actor):
    /// within its engage range, on its own counter, its alert counting as
    /// seen; else by gun_sight. Beyond the range its alert waits.
    bool looks(EnemyPart& segment, const retroeng::Vec3& feet);
    /// CLASSIC hover (state 6, 0x137545): along the soldier's trail.
    void move_hover(float dt, bool see, const retroeng::Vec3& player);
    /// CLASSIC HK (state 9, 0x13cb00): turns, flies on and climbs by DOS's
    /// rates.
    void move_hk(float dt, const retroeng::Vec3& player);
    /// How deep the HK's reach `reach` runs into the level along its way
    /// (0x13ad2e's overlap); none: nothing in reach.
    std::optional<float> hk_overlap(float reach);
    /// One hover step; false when it holds no point and stands (no stamp
    /// refresh).
    bool step_hover(float dt, bool see);
    /// How a CLASSIC hover's step went: whole, along a wall, not at all.
    enum class HoverStep { Free, Slid, Blocked };
    HoverStep slide_hover(const retroeng::Vec3& step);
    /// A CLASSIC hover's collision body (dw8's shape).
    const retroeng::physics::SphereBody& hover_balls();
    /// A flying mine's arming near him, once.
    /// CLASSIC mine (motion kind 3): arms, then true within dw29 of his eye.
    bool mine_blows(const retroeng::Vec3& feet);
    void arm(const retroeng::Vec3& feet);
    /// The vertical step a hover wants: over the floor, under a ceiling.
    /// A hover (globe, drone, scout) wants up to flyer_min_alt over what lies
    /// under it and ahead. Under open sky that is the highest surface (roofs);
    /// under a ceiling it is the floor, and the hover keeps the ceiling gap
    /// under the ceiling (negative: sink away from it). Indoors the highest
    /// surface is the roof, which lifted it into the ceiling and out of sight
    /// for good (#23).
    float hover_need();
    /// The flat heading of a step: a flying mine in sight homes straight.
    retroeng::Vec3 mine_way(bool see, const retroeng::Vec3& to);
    /// A flying mine with the soldier in sight: it homes on him.
    bool homes(bool see);
    /// The first surface below `at`; -inf when none.
    float floor_under(const retroeng::Vec3& at);
    std::optional<std::vector<float>> parts_hp() const;
    /// Each segment's counter, last answer, pending alert and swapped muzzle,
    /// a byte each (the root's: its muzzle alone).
    std::vector<std::uint8_t> parts_senses() const;
    /// A snapshot's segments put back; none kept (an older save): every one
    /// whole.
    void restore_parts(const RobotSnapshot& s);
    /// 0x12a280: the alert bit on a segment's actor and every one under it.
    static void alert(EnemyPart& part);

    bool terminator() const {
        return type_index_ >= 33 && type_index_ <= 38;
    }

    EnemyContext* ctx_ = nullptr;
    int type_index_ = 0;
    RobotId serial_ = next_robot_id();
    const formats::EnemyType* type_ = nullptr;
    retroeng::Vec3 position_{};
    float yaw_ = 0.0f;
    float max_hp_ = 0.0f;
    float move_speed_ = 0.0f;
    float turn_rate_ = 0.0f;
    float foot_offset_ = 0.0f;
    /// The root's place and yaw at the previous tick's end (interpolation).
    retroeng::Vec3 previous_position_{};
    float previous_yaw_ = 0.0f;
    /// The bob's phase (radians) and its drop under the place now and at the
    /// last tick's end.
    float bob_phase_ = 0.0f;
    float bob_ = 0.0f;
    float previous_bob_ = 0.0f;
    /// The root's pitch and roll after its yaw (tilt).
    retroeng::Mat4 root_tilt_ = retroeng::Mat4::identity();
    /// surface_at's gathered column, kept between calls.
    std::vector<retroeng::physics::Triangle> column_;
    /// A hover's point on the soldier's trail (0 none) and its stamp there.
    int node_ = 0;
    int node_stamp_ = 0;
    /// A CLASSIC HK's forward speed, turn rate (radians/s) and climb (u/s);
    /// a load starts them over.
    float hk_speed_ = 0.0f;
    float hk_turn_ = 0.0f;
    float hk_climb_ = 0.0f;
    bool is_stationary_ = false;
    bool is_flying_ = false;
    bool is_passive_ = false;
    bool dead_ = false;
    bool hidden_ = false;
    bool on_path_ = false;
    bool indestructible_ = false;
    float dormant_distance_ = 0.0f;
    int marker_offset_ = -1;
    int death_act_ = 0;
    int death_state_ = 0;
    int spawn_source_ = -1;
    bool sees_ = false;

    std::unique_ptr<EnemyPart> root_;
    std::unique_ptr<AisBrain> brain_;
    std::vector<EnemyPart*> turrets_;
    std::vector<EnemyPart*> machines_;
    std::vector<EnemyPart*> segments_;

    bool init_done_ = false;
    bool alert_ = false;
    bool armed_ = false;
    std::optional<retroeng::physics::SphereBody> hover_balls_;
    int sense_count_ = 0;
    bool perceived_ = false;
    bool blocked_ = false;
    retroeng::Vec3 wander_target_{};
    float wander_t_ = 0.0f;
    float strip_t_ = 0.0f;
    int kamikaze_ = -1;
    float root_rest_yaw_ = 0.0f;

    retroeng::Vec3 bounds_centre_{};
    retroeng::Vec3 half_size_{30.0f, 30.0f, 30.0f};
    float body_height_ = 0.0f;
    float body_size_ = 0.0f;
    float radius_ = hit_min;
    int shots_fired_ = 0;

    // Improved AI: the sighting, the way round obstacles, the flyer's hull.
    /// IMPROVED's draws: this robot's own stream, never the shared rng().
    retroeng::SimRandom improved_rng_;
    RobotAlert alert_state_ = RobotAlert::Idle;
    float alert_t_ = 0.0f;
    retroeng::Vec3 post_{};
    retroeng::Vec3 spot_{};
    retroeng::Vec3 hold_at_{};
    std::optional<float> face_;
    bool pausing_ = false;
    float look_yaw_ = 0.0f;
    float look_base_ = 0.0f;
    int looks_ = 0;
    int heard_seq_ = 0;
    /// When it last told the others of a hit on it (the robots' clock): once
    /// a tick.
    double witness_clock_ = std::numeric_limits<double>::quiet_NaN();
    retroeng::Vec3 seen_at_{};
    /// Seconds since seen_at_ (a load starts it over).
    float seen_t_ = 0.0f;
    retroeng::Vec3 seen_vel_{};
    retroeng::Vec3 search_dir_{};
    int lead_ = 0;
    int slot_ = 0;
    float lead_t_ = 0.0f;
    bool contact_ = false;
    float lost_t_ = 0.0f;
    float react_t_ = 0.0f;
    retroeng::Vec3 aim_dir_{0.0f, 0.0f, -1.0f};
    bool token_ = false;
    float token_t_ = 0.0f;
    int token_shots_ = 0;
    float token_rest_ = 0.0f;
    /// Seconds since its last combat tick (Robots ages it each tick): kept in
    /// a save, so a load deals the tokens as the run without one.
    float stale_t_ = stale_time + 1.0f;
    std::optional<retroeng::Vec3> cover_;
    float cover_t_ = 0.0f;
    bool cover_held_ = false;
    float cover_rest_ = 0.0f;
    int cover_try_ = 0;
    std::optional<retroeng::Vec3> flank_;
    int flank_side_ = 1;
    int strafe_ = 1;
    float strafe_t_ = 0.0f;
    std::optional<retroeng::Vec3> last_seen_;
    float memory_t_ = 0.0f;
    bool searching_ = false;
    /// Investigating where he shot from (witnessed): a neighbour's alarm,
    /// which only names its own place, does not redirect it.
    bool witness_spot_ = false;
    retroeng::Vec3 search_spot_{};
    float search_t_ = 0.0f;
    bool following_ = false;
    float follow_t_ = 0.0f;
    int follow_side_ = 1;
    float met_at_ = 0.0f;
    float back_off_t_ = 0.0f;
    float back_off_yaw_ = 0.0f;
    float stuck_t_ = 0.0f;
    float still_t_ = 0.0f;
    retroeng::Vec3 stuck_from_{};
    std::optional<retroeng::Vec3> side_step_;
    int side_step_side_ = 1;

    // The nav path: the corners, the one next, where it leads, when to ask
    // again.
    std::vector<retroeng::Vec3> nav_corners_;
    int nav_corner_ = 0;
    std::optional<retroeng::Vec3> nav_to_;
    float repath_t_ = 0.0f;
    navigation::PathResult nav_result_ = navigation::PathResult::None;
    NavStep nav_step_ = NavStep::Straight;
    /// The drop probe's reach ahead: DOS's, and the least on a path.
    float drop_look_ = 120.0f;
    /// How far ahead the way is probed before leaving an obstacle (a nav path
    /// shortens it to its next corner).
    float clear_ = 400.0f;
    float avoid_t_ = 0.0f;
    float avoid_yaw_ = 0.0f;
    std::optional<float> climb_to_;
    std::optional<retroeng::physics::SphereBody> hull_;
    float hull_yaw_ = std::numeric_limits<float>::quiet_NaN();
    /// The hull's layout at yaw 0; which re-aim was last pushed out of the
    /// level (C#: the hull object kept).
    std::optional<std::vector<retroeng::Vec3>> hull_local_;
    float hull_radius_ = 0.0f;
    int hull_version_ = 0;
    int kept_hull_ = -1;
    float follow_yaw_ = 0.0f;
    int follow_probe_ = 0;
    int clear_ticks_ = 0;
    retroeng::Vec3 clear_dir_{};
    retroeng::Vec3 clear_from_{};
    int unstuck_ = 0;
};

}  // namespace skynet::enemies
