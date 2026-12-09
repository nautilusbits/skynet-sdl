#pragma once

// Port of SkyNet.Game/Net/BotBrain.cs (the Godot port's bot_brain.gd, its
// constants and its rules, with Quake III's nodes, goals and aim as ideas):
// one deathmatch bot on the server, a BotState machine. It acquires players in
// its view cone (a ray through the level's collision from eye to eye), turns to
// a hit and to a shot it hears, keeps a weapon-dependent distance while
// strafing, aims with BotAim, fires bursts with a skill- and trait-dependent
// spread, seeks items and free vehicles by value over travel time, jumps what
// blocks it at the knee, and grabs the items it walks over. Its character is
// BotTraits.
//
// It moves with the soldier's own PlayerController (DOS walk/run numbers,
// gravity, jump, step-up, fall damage and the campaign's collision), fed as if
// its keys were held: forward and sidestep with RUN, JUMP when blocked; the
// other bodies block it (BodyBlock).
//
// Its shots are the DOS weapon's: the weapon and ammo tables' points as a human
// player's weapon deals them (no skill scale); a bullet is a ray, the shotgun's
// (and the super UZI's) also DOS's radial blast where it lands (ammo damage
// negative: a blast of |damage|), a laser, plasma or rocket a bolt flying at the
// record's speed for the ammo's life, a launcher's shell a lobbed body that
// bounces; whatever blasts strikes every body in reach with a clear line, the
// bot itself too. A weapon item it takes is put in hand unless it is worse.
//
// No clock of its own: step() moves it on, so tests drive it by hand.
//
//   BotSenses ─► BotBrain (the state) ─► BotGoals ─► BotPath ─► BotLegs
//       │                             └► BotDriver (a vehicle)
//       └────────────────────────────► BotGun ─► BotShots

#include <memory>
#include <optional>
#include <random>
#include <vector>

#include "gameplay/campaign/pickup_table.h"
#include "net/bot_claims.h"
#include "net/bot_driver.h"
#include "net/bot_goals.h"
#include "net/bot_gun.h"
#include "net/bot_legs.h"
#include "net/bot_output.h"
#include "net/bot_path.h"
#include "net/bot_ride.h"
#include "net/bot_self.h"
#include "net/bot_senses.h"
#include "net/bot_shots.h"
#include "net/bot_traits.h"
#include "net/dm_server.h"
#include "retroeng/core/math.h"
#include "retroeng/physics/collision_world.h"
#include "world/navigation/nav_mesh.h"

namespace skynet::net {

using retroeng::Vec3;

/// What a bot is about (Quake III's AI nodes):
///
///   SeekItem ── enemy in sight ──► Fight ── hurt / outgunned ──► Retreat ── healed, timed out ──► SeekItem
///      ▲  │                         │  ▲                           (fires back while it runs)
///      │  └ heard a shot / hit ──►  ▼  │ seen again
///      └──── searched, gave up ── Chase (last seen / heard place, 5-10 s)
///   SeekItem ── reached its vehicle goal ──► Ride ── wrecked, stuck, hull low, cut off ──► SeekItem
enum class BotState {
    /// To the best item or vehicle by value over travel time; walks when
    /// nothing presses.
    SeekItem,
    /// An enemy in sight: keeps the weapon's range, strafes, shoots.
    Fight,
    /// The enemy lost (or a noise, a hit from nowhere): to where it was last
    /// known.
    Chase,
    /// Hurt or outgunned: away to health or armour, shooting back.
    Retreat,
    /// In a jeep or an HK.
    Ride,
};

class BotBrain {
public:
    static constexpr float pose_interval = 0.05f;
    /// bot_brain.gd GRAB_RANGE_H / GRAB_RANGE_V + 60 (the DOS 80 / 160 reach,
    /// a little taller for a body standing on a step).
    static constexpr float grab_across =
        campaign::PickupTable::grab_across;
    static constexpr float grab_vertical =
        campaign::PickupTable::grab_vertical + 60.0f;
    static constexpr float pickup_interval = 0.4f;

    /// `nav`: the arena's mesh for the bots; null: straight at the goal (the
    /// Godot port's way). `rides`: what it drives with (the jeep's mesh and the
    /// HK's ceiling); none: no mesh, no ceiling. `traits`: its character.
    /// `claims`: the vehicles the server's bots head for; null: its own (no
    /// other bots).
    BotBrain(int id, int skill,
             retroeng::physics::CollisionWorld& world,
             const weapons::WeaponTable& table, std::mt19937& rng,
             std::shared_ptr<const navigation::NavMesh> nav = nullptr,
             const BotRides& rides = BotRides::none(),
             const BotTraits& traits = BotTraits::average(),
             BotClaims* claims = nullptr);

    BotBrain(const BotBrain&) = delete;
    BotBrain& operator=(const BotBrain&) = delete;

    const BotSelf& self() const { return self_; }
    int id() const { return self_.id; }

    /// Its node now (set at each think).
    BotState state() const { return state_; }

    player::PlayerController& body() { return self_.body; }
    /// The weapon record in hand.
    int weapon() const { return self_.weapon; }
    void hold(int weapon) { self_.weapon = weapon; }
    /// Weapon items taken and put in hand.
    int weapons_taken() const { return weapons_taken_; }

    BotSenses& senses() { return senses_; }
    const BotGoals& goals() const { return goals_; }
    BotLegs& legs() { return legs_; }
    const BotDriver& driver() const { return driver_; }
    const BotGun& gun() const { return gun_; }
    const BotShots& shots() const { return shots_; }
    /// The nav path's corners still ahead (empty: none, or no mesh); driving,
    /// the jeep's.
    std::vector<Vec3> path() const;

    /// A new life: at the spawn, on foot, a fresh weapon, no target, no goal.
    void spawn(const Vec3& feet, float yaw);

    /// The server gave it item `sprite`: a weapon it can carry goes in hand
    /// (as the soldier's pickup selects the weapon it grants) unless it is
    /// worse than the one held.
    bool took(int sprite);

    /// The server gave it `item` at `now`: not sought again until it is back
    /// (DmProtocol::pickup_respawn).
    void took(const DmPickup& item, double now);

    /// One tick of `dt` seconds while alive and the round runs.
    void step(float dt, DmServer& server, BotOutput& output);

    /// The players in view, the items underfoot, then the node.
    void think(DmServer& server, BotOutput& output);

    /// A hit from `attacker`: it looks round for a moment, and an attacker out
    /// of sight (or nearer than the one it fights) becomes the target, chased
    /// from where he stands now; the view turns there after the reaction time.
    void hurt(int attacker, DmServer& server) {
        senses_.hurt(attacker, server);
    }

    /// A gun or a blast at `at` (`source` its player): heard within its radius
    /// when nobody is in sight; the lost target heard again is placed, else
    /// the noise is looked into.
    void hear(int source, const Vec3& at, NoiseKind kind);

    /// A roaming goal (BotGoals::pick).
    void pick_goal(DmServer& server);

    /// The bot's shots in the air, stepped while it is dead too (BotShots).
    void step_shots(float dt, DmServer& server, BotOutput& output);

private:
    /// How the seat was left.
    enum class Exit {
        /// The bot climbed out (the server is told).
        Asked,
        /// The server put it out (a wreck).
        PutOut,
    };

    void pick_weapon();
    void check_pickups(DmServer& server, BotOutput& output);
    void send_pose(float dt, BotOutput& output);

    // nodes
    void transition(DmServer& server);
    bool outmatched(float share, const DmPlayer& enemy) const;
    float recover_share() const;
    void pick_retreat(DmServer& server, const Vec3& enemy);

    // the nodes' legs
    void move(float dt, DmServer& server, BotOutput& output);
    Vec3 leg(DmServer& server, float dt);
    void on_stuck(DmServer& server);
    bool hurried() const;
    Vec3 fight_move(DmServer& server, float dt);
    Vec3 chase_move(DmServer& server, float dt);
    Vec3 retreat_move(DmServer& server, float dt);
    Vec3 seek_move(DmServer& server, float dt);
    Vec3 to_goal(float dt);

    // the ride
    void decide(DmServer& server);
    bool enemy_first(DmServer& server, const Vec3& vehicle) const;
    Vec3 to_vehicle(DmServer& server, float dt);
    void get_out(DmServer& server, Exit how);

    BotSelf self_;
    BotClaims own_claims_;
    BotSenses senses_;
    BotPath path_;
    BotGoals goals_;
    BotLegs legs_;
    BotDriver driver_;
    BotShots shots_;
    BotGun gun_;
    BotState state_ = BotState::SeekItem;
    int weapons_taken_ = 0;

    // The think rotation: bot n thinks on tick (n x phase stride) mod the
    // think ticks, so a dozen never think on one tick.
    int phase_ = 0;
    int tick_ = 0;
    float pose_t_ = 0.0f;
    float pickup_t_ = 0.0f;
    float retreat_t_ = 0.0f;
    float decide_t_ = 0.0f;
};

}  // namespace skynet::net
