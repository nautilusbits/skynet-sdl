#pragma once

// Port of SkyNet.Game/Enemies/Robots.cs: the robots of one level, built from
// the map's enemy-start markers (type 2) and its 0xF3 spawn sprites (hidden
// until their chain fires), ticked against the soldier, struck through the
// WeaponSystem's targets and shooting through WeaponSystem::enemy_fire. Deaths
// fling the type's wreck parts (Wreckage), explode the segments whose death
// spec says so (explodes_on_death: the effect plus the death blast 75, 0.375 s
// later, at the soldier and the other robots), and raise death_act for the
// behaviour (LevelBehaviour's RobotAct). Ported from the Godot port's
// level_loader.gd (enemy placement) and enemy.gd.

#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <unordered_set>
#include <vector>

#include "retroeng/core/sim_random.h"
#include "gameplay/enemies/enemy.h"
#include "world/behaviour/path_vehicle.h"
#include "gameplay/enemies/player_trail.h"
#include "gameplay/enemies/wreckage.h"
#include "gameplay/weapons/projectile.h"

namespace retroeng::physics {
class CollisionWorld;
struct Triangle;
}  // namespace retroeng::physics

namespace skynet::audio {
class SoundBank;
}  // namespace skynet::audio

namespace skynet::weapons {
class WeaponSystem;
struct ShotReport;
struct AmmoRecord;
}  // namespace skynet::weapons

namespace skynet::visibility {
class CellPvs;
}  // namespace skynet::visibility

namespace skynet::enemies {

class Robots : public EnemyContext {
public:
    /// DOS places a start marker's robot at Y + 0x10 (FUN_00129f39); a spawn
    /// sprite's at its own Y.
    static constexpr int marker_lift = 0x10;
    /// SpawnEnemiesInit builds at most 50 spawn-sprite robots.
    static constexpr int max_spawns = 50;
    /// FUN_0012a52c stands a new robot on the floor only when the floor is
    /// within this of its Y.
    static constexpr int stand_window = 0x50;
    /// The ammo type a robot fires when its own is out of the table.
    static constexpr int fallback_ammo = 15;
    /// Half the height of the column stand_surface gathers (the ground is read
    /// at any height).
    static constexpr float surface_gather = 1e5f;
    /// The walkers, whose shots alone DOS flashes (0x13c600).
    static constexpr int walker_state = 7;

    /// What the flash of a robot of `state` is.
    static weapons::EffectKind flash_of(int state);

    Robots(const formats::AisData& ais, EnemyModels& models,
           retroeng::physics::CollisionWorld& world,
           weapons::WeaponSystem* weapons = nullptr, int seed = 1,
           retroeng::SimRandom* random = nullptr);

    // ---- EnemyContext -----------------------------------------------------
    const formats::AisData& ais() const override { return ais_; }
    EnemyModels& models() override { return models_; }
    retroeng::physics::CollisionWorld& world() override { return world_; }
    retroeng::SimRandom& rng() override { return *rng_; }
    retroeng::SimRandom new_improved_rng() override;
    const Difficulty& difficulty() const override { return difficulty_; }
    RobotAi ai() const override { return ai_; }
    bool hold_fire() const override { return hold_fire_; }
    /// 0x12a57e: each new actor's perception counter, dealt round-robin 1, 2,
    /// 3, 0, ...
    int next_sense_phase() override;

    void sound(int id, const retroeng::Vec3& at,
               AisSoundSource source) override;
    void hit_sound(const retroeng::Vec3& at) override;
    void hurt_player(float points, DamageKind kind,
                     const retroeng::Vec3& at) override;
    void shoot(Enemy& robot, int ammo_type, const retroeng::Vec3& muzzle,
               const retroeng::Vec3& dir, float speed) override;
    void bomb(Enemy& robot, int ammo_type, const retroeng::Vec3& at) override;
    float blast_strength(int ammo_type) const override;
    void raise_death_act(int act, int marker, Enemy& robot) override;
    void destroyed(Enemy& robot, bool trap) override;
    /// A DOS frame began this tick: robots roll their fire once a frame
    /// (0x13c17a). DOS's rate is the machine's (5..50, 0x124c38); the port
    /// counts dos_fps.
    bool frame_due() const override { return frame_due_; }
    float player_eye() const override { return player_eye_; }
    void set_player_eye(float eye) { player_eye_ = eye; }
    /// Where the soldier went: the hovers follow it out of sight (0x137545).
    const PlayerTrail& trail() const override { return trail_; }
    /// The map is outdoors (MAP +0x2344 = 1, [0x24c96]): a hover keeps under
    /// its ceiling.
    bool outdoor() const override;
    /// State 12's wake (0x14305e): TEXTURE.367 half the model's radius toward
    /// the soldier, sized 20 per two radius units (0x143034), sound 0x26
    /// there and at the robot.
    void woke(Enemy& robot, const retroeng::Vec3& player) override;
    /// EnemyKill (0x129f30) on one segment, not the root: its parts thrown
    /// and its children's, each exploding by its own spec; it leaves its
    /// parent's list (0x12a00b) and is not drawn, run or struck again. No
    /// act, no kill: the robot fights on.
    void part_destroyed(Enemy& robot, EnemyPart& part) override;
    bool heard(const retroeng::Vec3& ear, int& seq,
               retroeng::Vec3& at) const override;
    void alarm(const Enemy& from) override;
    void witness(const Enemy& victim) override;

    /// A noise IMPROVED robots may hear (CLASSIC: none listens). No
    /// allocation: a ring.
    void noise(const retroeng::Vec3& at, NoiseKind kind);

    /// IMPROVED: at most this many roaming robots fire at the soldier freely
    /// at once (the rest at a reduced rate).
    static constexpr int max_attackers = 5;

    /// The port's DOS frame rate for the fire roll (DOS's is the machine's,
    /// 5..50, 0x124c38).
    static constexpr double dos_fps = 35.0;
    /// The robots' own clock (seconds run), counting DOS frames for the fire
    /// roll and stamping the trail.
    double clock() const override { return clock_; }
    /// The trail and the clock for a save; empty before the soldier was seen.
    std::optional<SavedTrail> save_trail() const;
    /// A saved trail and clock put back (none: filled again where he stands).
    void restore_trail(const std::optional<SavedTrail>& saved);
    /// The id a map keeps a robot's fate under: its marker, else its spawn
    /// sprite.
    static int id(const Enemy& robot);
    /// Segments shot off on an earlier visit stay off, quietly (by id: the
    /// robot's shot-off bits): DOS replays the map's logged EnemyKill on that
    /// segment's record (0x129f30 logs kind 3; 0x12e7f0 replays it).
    void shoot_off(const std::map<int, std::uint64_t>& parts);

    // ---- the set ----------------------------------------------------------

    weapons::WeaponSystem* weapons() const { return weapons_; }
    audio::SoundBank* sounds = nullptr;
    /// The simulation's generator (the session's: every robot, its brain and
    /// its wreckage draw from it).
    retroeng::SimRandom& simulation_rng() { return *rng_; }
    /// Draws for sound alone (which explosion sample plays): never the
    /// simulation's.
    retroeng::SimRandom cosmetic{0x5EED};

    const std::vector<std::unique_ptr<Enemy>>& all() const override {
        return all_;
    }

    /// The actors DOS's sweep lists round `player` (0x12984d -> [0x4c808]):
    /// the ones in the activity window (TickWindow; IMPROVED's under that AI)
    /// whose flags have none of 0x2c (killed 4, dormant 8, hidden 0x20). The
    /// motion detector plots these.
    std::vector<const Enemy*> listed(const retroeng::Vec3& player) const;
    /// The walkers' nav meshes (IMPROVED only; null: they head straight for
    /// their goals).
    const RobotNav* nav() const override { return nav_.get(); }

    /// Console `navmesh on`: the walkers' meshes and paths are drawn
    /// (EnemyRenderer).
    bool show_nav = false;

    /// The walkers' nav meshes, baked once when IMPROVED plays (RobotNav).
    void set_nav(std::shared_ptr<RobotNav> nav) { nav_ = std::move(nav); }

    /// The indoor map's cell PVS the renderer culls with; null: all drawn.
    const std::shared_ptr<const visibility::CellPvs>& pvs() const {
        return pvs_;
    }
    void set_pvs(std::shared_ptr<const visibility::CellPvs> pvs) {
        pvs_ = std::move(pvs);
    }
    std::vector<Enemy*> active() const;
    /// The wreck parts the destroyed robots threw (DOS state-1 actors),
    /// flying until they go off.
    Wreckage& wreckage() { return wreckage_; }
    const Wreckage& wreckage() const { return wreckage_; }
    /// Death blasts thrown and not yet gone off (each 0.375 s after its
    /// explosion).
    int pending_blasts() const {
        return static_cast<int>(blasts_.size());
    }
    /// No robot fires (verifier runs).
    void set_hold_fire(bool hold_fire) { hold_fire_ = hold_fire; }
    /// The level's path vehicles (LevelBehaviour::paths): a robot on a path
    /// stands where its machine has driven. Null: the path robots stay at
    /// their markers.
    behaviour::PathVehicles* paths = nullptr;

    /// The four multipliers; also sets the weapons' damage to machines and to
    /// the soldier.
    void set_difficulty(const Difficulty& difficulty);
    float damage_to_enemy() const { return difficulty_.damage_to_enemy; }

    /// ROBOT AI: DOS's movement (Classic, the default here) or the Improved
    /// one.
    void set_ai(RobotAi ai) { ai_ = ai; }

    /// A robot whose marker carries an act with state bit 2 was destroyed.
    std::function<void(const RobotActEvent&)> death_act;
    /// A robot was destroyed (after its act).
    std::function<void(Enemy&)> died;
    /// A segment was shot off a robot that lives on.
    std::function<void(Enemy&)> part_lost;

    /// Places the robots of `map`: start markers, then spawn sprites.
    void populate(const formats::MapFile& map);

    /// One robot of `type` (registered as a weapons target).
    Enemy& add(int type, retroeng::Vec3 position, float yaw = 0.0f,
               int marker_offset = -1, int spawn_source = -1);

    /// Where DOS stands a new robot (FUN_0012a52c): the type record's stand
    /// height (+0x18) over the surface within stand_window, or `position`
    /// unchanged.
    retroeng::Vec3 stand_on_floor(int type, retroeng::Vec3 position);
    /// FUN_00138d00's surface under a position: the highest upward face the
    /// segment crosses (mesh cells included) or the outdoor ground.
    /// The segment runs from stand_window above `position` to as far below it
    /// (SKYNET.EXE v1.01); the face's world normal points up (0x138ebf: hit
    /// +0x14 < 0, Y down), of the variant-1 meshes without the 0x40 bit linked
    /// in the four map cells (1024 u) round (x - 512, z - 512) (0x136cb7 per
    /// cell); outdoors the WLD ground straight under or over the point wins
    /// when it is higher or nothing was crossed (0x14575d, not limited to the
    /// segment); indoors with nothing crossed DOS returns Y 0xE10 (here -3600,
    /// far out of the window). Level axes (Y up).
    float stand_surface(const retroeng::Vec3& position);

    /// Robots destroyed on an earlier visit (by marker or spawn-sprite offset)
    /// stay gone: dead without a blast, an act or a target.
    void retire(const std::vector<int>& offsets);

    /// Takes every robot off the weapons' targets (the map is left).
    void detach();

    /// Every robot as it stands, in the order populate built them (a save).
    std::vector<RobotSnapshot> snapshot() const;
    /// Puts a snapshot back onto the robots populate built from the same map:
    /// matched by position in the list and checked by marker; a robot that
    /// died is taken off the targets. The death blasts in flight are dropped.
    /// False when the lists differ.
    bool restore(const std::vector<RobotSnapshot>& robots);

    /// The 0xF3 sprite at `source` fired (the behaviour's spawn): its robot
    /// comes out.
    bool spawn(int source);

    /// The robots run by the last tick (the activity window's catch).
    int ticked() const { return ticked_; }
    /// The centre of the activity window: the soldier's feet as last seen
    /// (null: never).
    const std::optional<retroeng::Vec3>& window_centre() const {
        return centre_;
    }

    /// One tick: the robots in DOS's activity window (the 5x5 map cells round
    /// the soldier) run against his feet (empty: none, the window stays where
    /// he was last seen); the rest stand frozen as they are. The very first
    /// tick runs every robot once, as DOS gives each start-marker robot one run
    /// while it builds the map (0x12a439). Then the death blasts.
    void tick(float dt, const std::optional<retroeng::Vec3>& player);

    /// EnemyKill's blast (75) at `at`: 115 - d to the soldier and to every
    /// robot segment and breakable map record in reach with a clear line,
    /// unscaled by the difficulty.
    void death_blast_at(const retroeng::Vec3& at);

    /// Whether EnemyKill (v1.01 0x129f30) runs the actor's own explosion after
    /// its parts. The death spec (+0x10) decides: 0 nothing; 1 the explosion
    /// alone; a spec of kind 0 its one part and no explosion; kind 1 every part
    /// then the explosion; any other kind nothing.
    static bool explodes_on_death(const formats::EnemyType* type);

private:
    /// Each segment a target of its own (issue #58: each is a map record).
    void add_targets(Enemy& robot);
    /// A restored robot's targets: its whole segments while it lives, none
    /// once dead.
    void sync_targets(Enemy& robot);
    void remove_targets(Enemy& robot);
    /// A segment's own explosion (0x124793): the effect, one of four sounds,
    /// the blast 75.
    void explode(const EnemyPart& segment);
    bool clear(const retroeng::Vec3& from, const retroeng::Vec3& to) const;
    /// A wreck part touched the world: its own EnemyKill (0x124793) - the
    /// explosion, one of the four explosion sounds and the death blast 75.
    void part_exploded(const retroeng::Vec3& at, const WreckPart& part);
    /// The ammo record a robot's ammo type fires (an unknown type:
    /// fallback_ammo).
    static const weapons::AmmoRecord& ammo_of(
        const weapons::WeaponSystem& weapons, int ammo_type);
    /// A shell's burst or a shot's impact (WeaponSystem::report_heard).
    void heard_impact(const weapons::ShotReport& report);
    /// The attack tokens, before the robots run: holders who lost him or
    /// died give theirs back, and so do those whose burst is over while
    /// others wait (alone, a robot keeps firing); the free ones go to those
    /// asking, lowest index first.
    void deal_tokens(float dt);
    /// His shot (WeaponSystem::shot_heard): heard, and kept as the origin
    /// of what it strikes.
    void heard_shot(const retroeng::Vec3& from);
    /// His shot struck at `at`: the robots within Enemy::near_miss were shot
    /// at.
    void near_miss(const retroeng::Vec3& at);
    /// Awake on the map: alive, shown, not dormant.
    static bool listens(const Enemy& r);
    /// No shot of his known: a save does not keep it (its shots in flight
    /// are not kept either), so a new map and a load start without one.
    void forget_shot();
    /// Where his last shot left from, if lately; else `none`.
    retroeng::Vec3 shot_origin(const retroeng::Vec3& none) const;

    /// His last shot: where it left from and when (clock()); a hit this
    /// long after (s: a rocket's flight, a grenade's fuse) is from there.
    static constexpr float shot_memory = 5.0f;
    std::optional<retroeng::Vec3> shot_from_;
    double shot_clock_ = 0.0;

    /// The last noises (a ring: a robot reads the ones since its last look).
    static constexpr int noise_ring = 16;
    struct Noise {
        retroeng::Vec3 at{};
        float reach = 0.0f;
    };

    const formats::AisData& ais_;
    EnemyModels& models_;
    retroeng::physics::CollisionWorld& world_;
    weapons::WeaponSystem* weapons_ = nullptr;
    retroeng::SimRandom owned_rng_;
    retroeng::SimRandom* rng_ = nullptr;
    /// The session generator's state when the map was entered: IMPROVED's
    /// per-robot streams start from it.
    std::uint64_t improved_seed_ = 0;
    std::array<Noise, noise_ring> noises_{};
    /// Noises made so far; wraps (indices and gaps are taken unsigned).
    int noise_seq_ = 0;

    std::vector<std::unique_ptr<Enemy>> all_;
    std::vector<std::pair<float, retroeng::Vec3>> blasts_;
    Difficulty difficulty_ = Difficulty::medium;
    RobotAi ai_ = RobotAi::Classic;
    std::optional<retroeng::Vec3> centre_;
    std::function<void(const retroeng::Vec3&, const WreckPart&)> part_gone_;
    bool spawn_run_done_ = false;
    std::vector<retroeng::physics::Triangle> surface_tris_;
    const formats::MapFile* map_ = nullptr;
    int sense_phase_ = 0;
    bool hold_fire_ = false;
    /// The walkers' nav meshes (Improved AI's paths); null: none baked.
    std::shared_ptr<RobotNav> nav_;
    std::shared_ptr<const visibility::CellPvs> pvs_;
    Wreckage wreckage_;
    int ticked_ = 0;
    double clock_ = 0.0;
    bool frame_due_ = false;
    float player_eye_ = EnemyContext::player_eye();
    PlayerTrail trail_;
};

}  // namespace skynet::enemies
