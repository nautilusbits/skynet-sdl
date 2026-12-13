#pragma once

// Port of SkyNet.Game/Weapons/WeaponSystem.cs: the soldier's weapons in the
// world: the Inventory, firing (hitscan bullets, the pipe, bolts and rockets,
// lobbed shells and thrown items), the shots in flight against the
// CollisionWorld and the DamageTargets, impacts with their effect sprites and
// sounds, and DOS's radial blast. Ported from the Godot port's fly_camera.gd
// (_shoot, _throw_secondary, _melee_hit), projectile.gd, grenade.gd and
// explosion.gd, with the numbers from SKYNET.EXE's tables (WeaponTable). Run
// tick() once per fixed tick. World axes: Y up, -Z north.

#include <array>
#include <functional>
#include <optional>
#include <vector>

#include "retroeng/core/math.h"
#include "audio/sound_ids.h"
#include "gameplay/weapons/damage.h"
#include "gameplay/weapons/impact_pieces.h"
#include "gameplay/weapons/inventory.h"
#include "gameplay/weapons/projectile.h"
#include "gameplay/weapons/weapon_data.h"

namespace retroeng::physics {
class CollisionWorld;
}  // namespace retroeng::physics

namespace skynet::audio {
class SoundBank;
}  // namespace skynet::audio

namespace skynet {
class NightMoon;
}  // namespace skynet

namespace skynet::weapons {

/// The weapon keys of one tick: the triggers held, RUN (the rocket eye), and
/// the selections pressed (-1 none; `cycle` +/-1 for `'`/`;`).
struct WeaponInput {
    bool fire = false;
    /// C# `Throw` (the member cannot be spelled `throw`).
    bool throw_item = false;
    bool run = false;
    int select = -1;
    int select_thrown = -1;
    int cycle = 0;
    /// The touch screen's next thrown item.
    bool cycle_thrown = false;
    /// A number key's group (Inventory::key_groups); -1 none.
    int group = -1;
};

/// Where the soldier shoots from: the eye, the view and his velocity (the
/// muzzle leads by the distance he covers in the tick).
struct Shooter {
    retroeng::Vec3 eye;
    float yaw = 0.0f;
    float pitch = 0.0f;
    retroeng::Vec3 velocity;
};

/// A vehicle's gun mount (SkyNet.Game.Vehicles.VehicleGuns): while one is set,
/// FIRE fires its gun, THROW its rocket pod (DOS's secondary register in a
/// vehicle), and the weapon keys do nothing.
class WeaponMount {
public:
    virtual ~WeaponMount() = default;

    /// Once a tick before the triggers (the energy regen).
    virtual void tick(Inventory& inventory, float dt) = 0;

    /// The record the gun (`secondary` false) or the pod fires now and whether
    /// its muzzle's x is mirrored (the other barrel); null: no such
    /// gun.
    struct Triggered {
        int record = 0;
        bool mirror = false;
    };
    virtual std::optional<Triggered> trigger(bool secondary,
                                             Inventory& inventory) = 0;

    /// What the pull did (the barrel flips).
    virtual void fired(bool secondary, FireResult result) = 0;

    /// The shooter the mount fires as (the jeep's muzzle takes no lead).
    virtual Shooter aim(const Shooter& shooter) = 0;
};

/// What one shot or blast did (the scripted fire test prints these).
struct ShotReport {
    int weapon = -1;
    /// "wall", "hit", "melee", "swing", "clang", "burst", "impact", "bounce",
    /// "blast" or "blast-self" (the C# report's `What`).
    const char* what = "";
    retroeng::Vec3 point;
    int owner = -1;
    Damageable* target = nullptr;
    float points = 0.0f;
};

/// The view's basis: forward, right, up.
struct Basis {
    retroeng::Vec3 forward;
    retroeng::Vec3 right;
    retroeng::Vec3 up;
};

/// The rocket eye (docs rocket-eye.md): where the camera rides while a rocket
/// is followed.
struct RocketEye {
    retroeng::Vec3 eye;
    retroeng::Vec3 forward;
};

class WeaponSystem {
public:
    /// DOS adds 20 to every muzzle's z (FUN_00125caf).
    static constexpr float muzzle_ahead = 20.0f;
    /// A network game's bullet ray's reach (the soldier's own bullets fly as
    /// shots, 0x1261b1), and how far the aim point is looked for.
    static constexpr float hitscan_reach = 60000.0f;
    /// A robot's bullet with no speed of its own flies at the soldier's
    /// (weapon +0x18 of the guns).
    static constexpr float bullet_speed = 4500.0f;
    static constexpr float aim_reach = 20000.0f;
    /// The bullet impact puff's radius (Godot's hitscan Explosion.spawn).
    static constexpr float puff_radius = 40.0f;
    /// Thrown and lobbed bodies burst at this radius (grenade.gd).
    static constexpr float lobbed_burst_radius = 280.0f;
    /// The enhanced look's generated explosion of a lobbed grenade, as a share
    /// of lobbed_burst_radius (the DOS sprite's size reads far too big as a
    /// fireball).
    static constexpr float lobbed_cloud_scale = 0.45f;
    /// The same for a blasting projectile (rockets).
    static constexpr float rocket_cloud_scale = 0.7f;
    /// An effect nearer the eye than this is pushed out to it (DOS
    /// FUN_0012420f: 12), and none is drawn bigger than near_size_ratio of its
    /// distance (explosion.gd NEAR_SIZE_RATIO).
    static constexpr float near_min = 12.0f;
    /// DOS's effect size unit: 0x100 draws one texel per world unit (a map
    /// sprite's 0x100, 0x136f44); a bullet puff's ammo +0x10 of 128 is half
    /// its sprite (FUN_0012311f).
    static constexpr float dos_scale_unit = 256.0f;
    static constexpr float near_size_ratio = 0.4f;
    /// The muzzle flare, sized as in the Godot port: TEXTURE.219 record 0 for 0.08 s, 18
    /// units (26 for the shotgun), 70 units down the shot; at the gun art for
    /// the guns that fire from the eye. The player's own is only a light, just
    /// past the gun (own_flash_at).
    static constexpr int flash_bank = 219;
    static constexpr float flash_life = 0.08f;
    static constexpr retroeng::Vec3 flash_at_gun{15.0f, 12.0f, 40.0f};
    /// Each bounce of a thrown item plays this (jmpmet.raw).
    static constexpr int bounce_sound = audio::SoundIds::jump_metal;
    /// The difficulty's damage to enemies (0x5c510 column 2): LOW 1.5,
    /// MED 1.25, HIGH 1.0.
    static constexpr std::array<float, 3> damage_to_enemies_by_difficulty{
        1.5f, 1.25f, 1.0f};

    /// The record a robot's shots carry (index -1: not one of the soldier's
    /// weapons).
    static const WeaponRecord robot_weapon;

private:
    /// The satchel's ammo type (DOS compares the shot's type with 0x14).
    static constexpr int satchel_ammo = 20;
    /// A shot's explosion blasts this long after it is queued: its clock
    /// starts at 0 (0x12420f), runs at 0x180 a second and blasts at 0x90
    /// (0x12433a).
    static constexpr float blast_delay = 0x90 / static_cast<float>(0x180);

    /// A shot's blast waiting for its explosion's clock.
    struct QueuedBlast {
        retroeng::Vec3 at;
        float strength = 0.0f;
        int weapon = -1;
        float wait = blast_delay;
    };
    /// A planted satchel's wait: 360 x 16 clock steps at 0x180 (384) a second.
    static constexpr float satchel_fuse = 360.0f * 16.0f / 0x180;
    /// DOS's soldier on foot (table 0x38df9, copied by 0x1228ae): three
    /// spheres of body_radius this far under his eye; a shot at the eye
    /// strikes the top one (0x145232). Crouching, 0x12bffa puts the lower two
    /// at (eye - 20) / 2 and eye - 20 under it.
    static constexpr std::array<float, 3> body_drops{7.0f, 23.0f, 40.0f};
    static constexpr float crouch_drop_cut = 20.0f;
    /// The recoil winds back this fast (0x500000 in 16.16, 0x117d1a).
    static constexpr float recoil_return = 80.0f;
    static constexpr float body_radius = 15.0f;

public:

    WeaponSystem(const WeaponTable& table, retroeng::physics::CollisionWorld& world,
                 DamageTargets* targets = nullptr,
                 audio::SoundBank* sounds = nullptr);

    Inventory& inventory() { return inventory_; }
    const Inventory& inventory() const { return inventory_; }
    const WeaponTable& table() const { return inventory_.table(); }
    DamageTargets& targets() { return *targets_; }
    const DamageTargets& targets() const { return *targets_; }

    /// The soldier, hurt by blasts (unscaled) when set.
    Damageable* player = nullptr;
    audio::SoundBank* sounds = nullptr;
    /// Multiplies the direct hits on targets (default MED).
    float damage_to_enemies = damage_to_enemies_by_difficulty[1];
    /// Multiplies the direct hits of the robots' shots on the soldier (the
    /// difficulty's damage to the player: LOW 0.75, MED and HIGH 1).
    float damage_to_player = 1.0f;
    /// The vehicle's guns while riding; null on foot.
    WeaponMount* mount = nullptr;
    /// The night moon (NightMoon): a trigger pull with nothing under the
    /// crosshair may hit it; null on a map without one.
    NightMoon* moon = nullptr;
    /// Frames of an effect bank's record 0 (the renderer knows); empty: 8.
    std::function<int(int)> effect_frames;
    /// The map's surface is metal (its footsteps', PlayerSounds::Metal):
    /// bullets throw sparks there.
    bool metal_world = false;
    /// The terrain's height at world x, z outdoors (empty indoors):
    /// explosions stay over it (Blast::placement).
    GroundHeight ground;

    /// The sparks and fragments thrown where shots strike (ammo +0x2a/+0x2e).
    ImpactPieces pieces;

    /// Every impact and blast as it happens.
    std::function<void(const ShotReport&)> reported;
    /// A shot left (or the pipe swung): the record, and whether it was thrown
    /// (the view-model's cue).
    std::function<void(int, bool)> fired;
    /// A shot left: the record, where it left from and along what (a network
    /// game sends it on, and the other machines draw it with remote_fire()).
    std::function<void(int, const retroeng::Vec3&, const retroeng::Vec3&)> shot;
    /// Second listeners to shot and reported (the robots' ears), so the
    /// session's and the network's own hooks stay theirs.
    std::function<void(const retroeng::Vec3&)> shot_heard;
    std::function<void(const ShotReport&)> report_heard;

    const std::vector<Projectile>& projectiles() const { return projectiles_; }
    const std::vector<Effect>& effects() const { return effects_; }
    /// Where bolts struck lately (the enhanced look's impact flash; no
    /// simulation reads it).
    const std::vector<ImpactFlash>& impacts() const { return impacts_; }
    /// Where bullets struck walls, floors and props lately (the enhanced
    /// look's dust and sparks; no simulation reads it).
    const std::vector<BulletPuff>& puffs() const { return puffs_; }
    /// Explosions lately (the enhanced look's fireball and smoke; no
    /// simulation reads it).
    const std::vector<BlastCloud>& blasts() const { return blasts_; }
    /// What a steered rocket in hand would follow (DOS 0x125bef: the target
    /// under the crosshair, picked each tick); null otherwise. The HUD's LOCK
    /// shows it.
    Damageable* lock() const { return lock_; }

    /// The camera's recoil offset (render only): a shot sets it to the view
    /// direction x weapon +0x20 (0x126582), it winds back at recoil_return
    /// (0x117d1a) and the camera adds it to the eye (0x117acc).
    retroeng::Vec3 recoil() const { return recoil_; }

    /// The rocket eye (docs rocket-eye.md): 120 behind and 10 above the
    /// followed rocket, looking along its flight; null when no rocket is
    /// followed.
    std::optional<RocketEye> rocket_eye() const;

    /// One fixed tick: selections, triggers, the shots in flight and the
    /// effects.
    void tick(const WeaponInput& input, const Shooter& shooter, float dt);

    /// A tick's start: the shots' and the impact pieces' places become the ones
    /// the frames glide from (render interpolation, WeaponRenderer::capture).
    void keep_poses();

    static Basis basis(float yaw, float pitch);

    /// A muzzle offset (x right, y down, z ahead) from the eye, plus DOS's 20
    /// and the lead.
    static retroeng::Vec3 muzzle_point(const Shooter& s,
                                       const retroeng::Vec3& offset, float dt);

    /// Pulls the gun's trigger once (held: DOS auto-fire, paced by the
    /// cooldown).
    FireResult fire(const Shooter& s, bool run = false, float dt = 0.0f);
    FireResult fire_record(int record, const Shooter& s, bool run = false,
                           float dt = 0.0f, bool mirror = false);

    /// One press of THROW: the selected item leaves the left hand along the
    /// view at the record's speed plus its lift straight up.
    FireResult throw_item(const Shooter& s, float dt = 0.0f);

    /// Somebody else's shot in a network game, drawn and heard here but
    /// hurting nobody (the Godot port's dm_game.gd _on_fired: damage is the
    /// shooter's business): record `record` from `from` along `dir`, as `shot`
    /// gave them on the shooter's machine. The fire sound and the muzzle
    /// flash; a bullet's ray to its puff (none on a body); a bolt, rocket,
    /// shell or thrown item flying as its own and going off where it lands.
    /// `shooter` (its body) is passed through. False when the record is not one
    /// of the table's.
    bool remote_fire(int record, const retroeng::Vec3& from,
                     retroeng::Vec3 dir, Damageable* shooter = nullptr);

    /// A robot's shot (the Godot port's enemy.gd _shoot): ammo type `ammo`
    /// from `muzzle` along `dir`. A hitscan type strikes at once (the soldier,
    /// a machine, or a puff on the wall); the others fly at `speed` as
    /// projectiles that pass through `source` and strike the soldier. `flash`:
    /// Flash or AddedFlash.
    void enemy_fire(Damageable& source, const AmmoRecord& ammo,
                    const retroeng::Vec3& muzzle, const retroeng::Vec3& dir,
                    float speed, EffectKind flash = EffectKind::Flash);

    /// A robot's dropped body (the bomber's bomb, 0x122f64): ammo `ammo` let
    /// go at `at` with `velocity`, falling `fall` units/s^2; no flash.
    void enemy_drop(Damageable& source, const AmmoRecord& ammo,
                    const retroeng::Vec3& at, const retroeng::Vec3& velocity,
                    float fall);

    /// A blast's points at a distance and a target's pad (0: none).
    using BlastFalloff = std::function<float(float, float)>;

    /// DOS's radial blast at `at` over every live target (the one the shot
    /// struck too: FUN_00124886 spares none) and the soldier, each behind a
    /// clear line of sight; `spare` leaves out the targets it says (a network
    /// game's level blasts); `falloff` replaces Blast::damage.
    void blast_at(const retroeng::Vec3& at, float strength,
                  Damageable* except = nullptr, int weapon = -1,
                  const std::function<bool(Damageable&)>& spare = {},
                  const BlastFalloff& falloff = {});

    /// An effect animation (a robot's death: bank 358) of about `radius`;
    /// `dos_scale`: the ORIGINAL look's size in its sprite's texels (0:
    /// `radius`).
    void explosion(const retroeng::Vec3& at, int bank, float radius,
                   float dos_scale = 0.0f);

    /// A plain effect-bank animation, no blast cloud (a robot teleporting in,
    /// 0x143034).
    void warp(const retroeng::Vec3& at, int bank, float radius,
              float dos_scale);

    /// Drops every shot and effect (a level ends).
    void clear();

private:
    /// In a vehicle: no selections; FIRE is the gun, THROW the rocket pod,
    /// both through the gun's path (and its shared cooldown), the rockets
    /// followed with RUN held.
    void tick_mounted(WeaponMount& mount, const WeaponInput& input,
                      const Shooter& shooter, float dt);
    void tick_on_foot(const WeaponInput& input, const Shooter& shooter,
                      float dt);

    /// A trigger pull with nothing under the crosshair may hit the moon
    /// (FUN_001261b1: not the thrown items nor a vehicle's rocket pod, which
    /// go through FUN_001263cc).
    void moon_shot(FireResult result, const Shooter& s);

    /// DOS 0x125bef: the target under the crosshair, whole (0x13c3b3 walks to
    /// the root); only for a steered rocket in hand, and none while a
    /// rocket's eye is the view.
    Damageable* pick(const Shooter& s) const;

    /// Where a hostile ray meets the soldier: a hull's own body, else his DOS
    /// body (body_drops) under the eye.
    static bool ray_player(const Damageable& player,
                           const retroeng::Vec3& origin,
                           const retroeng::Vec3& dir, float& distance);

    /// A satchel's landing (DOS v1.01 0x1234b6, ammo type 20): no hit, sound
    /// or pieces; it lies as its sprite and its explosion is queued with the
    /// effect clock at -360 << 4 (0x1234d7), which runs at 0x180 a second
    /// (0x12433a): satchel_fuse later it goes off.
    void plant(Projectile& p, const retroeng::Vec3& at,
               const retroeng::Vec3& normal);
    /// A planted satchel: it goes off where it lies when its fuse runs out.
    void burn_fuse(Projectile& p, float left);

    /// A shot with the aim bit flies from its muzzle at the point under the
    /// crosshair; with nothing there (or the point behind the muzzle), along
    /// the view.
    retroeng::Vec3 shot_direction(const retroeng::Vec3& eye,
                                  const retroeng::Vec3& muzzle,
                                  const retroeng::Vec3& fwd, bool aimed) const;
    /// The player's own flash light: past the gun along `dir`, off a wall
    /// between the eye and there.
    retroeng::Vec3 own_flash_at(const retroeng::Vec3& eye,
                                const retroeng::Vec3& gun,
                                const retroeng::Vec3& dir) const;

    /// The nearest thing along a ray: a sphere target, a registered collision
    /// owner, or plain geometry (target null).
    bool trace(const retroeng::Vec3& origin, const retroeng::Vec3& dir,
               float reach, retroeng::Vec3& point, retroeng::Vec3& normal,
               int& owner, Damageable*& target,
               Damageable* ignore = nullptr, bool hostile = false) const;

    /// A bullet's end on something (DOS FUN_0012311f): the direct hit, the
    /// puff on anything but the soldier, the pieces and a queued blast.
    void bullet_hit(const Projectile& p, const retroeng::Vec3& at,
                    const retroeng::Vec3& normal, Damageable* target,
                    int owner);
    void launch(const WeaponRecord& w, const AmmoRecord& ammo,
                const retroeng::Vec3& from, const retroeng::Vec3& velocity,
                bool follow);
    void step_projectiles(float dt);
    /// Queues a shot's blast (blast_delay later).
    void queue_blast(const retroeng::Vec3& at, float strength, int weapon);
    /// Runs the queued blasts' clocks; the due ones go off.
    void step_blasts(float dt);
    /// A shot's end on something: the direct hit, the blast, the effect and the
    /// sound.
    void detonate(Projectile& p, const retroeng::Vec3& at,
                  const retroeng::Vec3& normal, Damageable* target, int owner,
                  const std::optional<retroeng::Vec3>& blast_at = {});
    /// A bullet's dust where it struck a surface (puffs(); the oldest goes
    /// when BulletPuff::max_kept are kept), sized by the shot's strength.
    void puff(const retroeng::Vec3& at, const retroeng::Vec3& normal,
              const retroeng::Vec3& incoming, const AmmoRecord& ammo);
    /// The ammo row's pieces (+0x2a count, +0x2e type) where a shot struck:
    /// along its flight bounced in the surface (FUN_0012311f -> FUN_0011f761).
    void spawn_pieces(const AmmoRecord& ammo, const retroeng::Vec3& at,
                      const retroeng::Vec3& incoming,
                      const retroeng::Vec3& normal);
    void strike(Damageable& target, float points, DamageKind kind,
                const retroeng::Vec3& at, const WeaponRecord& w, int owner);
    /// No level geometry between the blast and the target (its own triangles
    /// excepted).
    bool line_clear(const retroeng::Vec3& at, const Damageable& target) const;
    void flash(const retroeng::Vec3& at, float size, const AmmoRecord& ammo,
               EffectKind kind = EffectKind::Flash);
    /// An animation of an effect bank's record 0, sized as explosion.gd sizes
    /// it; a shot's impact keeps its `ammo` (the enhanced look's light colours
    /// it) and its `owner` (whose blasts shadow).
    void add_effect(int bank, retroeng::Vec3 at, float radius,
                    const AmmoRecord* ammo = nullptr,
                    EffectKind kind = EffectKind::Impact,
                    float cloud_scale = 1.0f, float dos_scale = 0.0f,
                    EffectOwner owner = EffectOwner::Other);
    void report(const ShotReport& r) const;
    void tell_shot(int record, const retroeng::Vec3& from,
                   const retroeng::Vec3& dir) const;

    Inventory inventory_;
    retroeng::physics::CollisionWorld* world_ = nullptr;
    DamageTargets owned_targets_;
    DamageTargets* targets_ = nullptr;
    std::vector<Projectile> projectiles_;
    std::vector<QueuedBlast> queued_;
    std::vector<Effect> effects_;
    std::vector<ImpactFlash> impacts_;
    std::vector<BulletPuff> puffs_;
    std::vector<BlastCloud> blasts_;
    int puff_seed_ = 0;
    Damageable* lock_ = nullptr;
    retroeng::Vec3 eye_;
    retroeng::Vec3 recoil_;
};

}  // namespace skynet::weapons
