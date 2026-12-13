#pragma once

// Port of SkyNet.Game/Weapons/Projectile.cs: a shot in flight (a straight bolt
// or rocket, or a lobbed body under gravity) with DOS's bounce (routine
// 0x1233ea), and the short-lived sprites and cosmetic clouds the weapons leave
// behind.

#include <optional>

#include "retroeng/core/math.h"
#include "core/interpolation.h"
#include "gameplay/weapons/damage.h"
#include "gameplay/weapons/weapon_data.h"

namespace skynet::weapons {

/// A shot in flight: a straight bolt or rocket (AmmoFamily::Bolt) or a lobbed
/// body under gravity (AmmoFamily::Gravity: the launcher's shell and the thrown
/// items). The records are the table's and outlive the shot.
class Projectile {
public:
    /// The fall of a robot's lobbed body (the Godot port's grenade.gd
    /// GRAVITY). The soldier's shots fall at their record's +0x1c instead
    /// (`fall`).
    static constexpr float gravity = 1400.0f;
    /// A steered rocket's turn (DOS 0x123fdc): at most 0x300 of 2048 a second
    /// (135 degrees), and the look-ahead of half its time to the target,
    /// 0x20 / 0x10000 s to 2 s.
    static constexpr float steer_rate = 0x300 / 2048.0f * 6.28318530718f;
    static constexpr float steer_look_min = 0x20 / 65536.0f;
    static constexpr float steer_look_max = 2.0f;
    /// A bounce keeps 0xAAAB/0x10000 of the speed (FUN_0011c19a ->
    /// FUN_0011c100).
    static constexpr float bounce_keep = 2.0f / 3.0f;
    /// Under this bounced speed it goes off.
    static constexpr float bounce_dead_speed = 50.0f;
    /// On a floor (normal up >= 252/256) it goes off at this bounced speed or
    /// less.
    static constexpr float bounce_rest_speed = 100.0f;
    static constexpr float bounce_floor_up = 252.0f / 256.0f;

    /// What a lobbed body does on touching a surface.
    enum class BounceOutcome { Detonate, Bounce };

    /// DOS ends a shot this far from its launch (0x12311f: cmp ecx, 0x1770).
    static constexpr float flight_range = 6000.0f;
    /// The port's cap (s) for a shot that never gets there: one that stands
    /// still (a modded speed of 0) or a rocket circling its target.
    static constexpr float max_flight = 60.0f;

    Projectile(const WeaponRecord& weapon, const AmmoRecord& ammo)
        : weapon_(&weapon), ammo_(&ammo) {}

    const WeaponRecord& weapon() const { return *weapon_; }
    const AmmoRecord& ammo() const { return *ammo_; }

    retroeng::Vec3 position;
    retroeng::Vec3 velocity;
    /// The place at the previous tick's end (render interpolation; never
    /// simulated).
    std::optional<retroeng::Vec3> previous;
    /// Where it was launched (DOS +0x1c); empty until its first tick.
    std::optional<retroeng::Vec3> launched;
    float age = 0.0f;
    bool done = false;
    /// The rocket eye follows it (ammo flag 0x08 and RUN held at launch).
    bool followed = false;
    int bounces = 0;
    /// A lobbed body's fall (units/s^2): DOS 0x1261b1/0x1263cc put the
    /// record's +0x1c in the shot's acceleration (392, the soldier's own
    /// gravity).
    float fall = gravity;
    /// What a steered rocket follows (DOS's tracker entry, 0x12543b); null:
    /// flies straight.
    Damageable* target = nullptr;
    /// Seconds until a planted satchel goes off; empty while it flies (or for
    /// any other shot).
    std::optional<float> fuse;
    /// Where a planted satchel's blast sits (Blast::placement); empty for any
    /// other shot.
    std::optional<retroeng::Vec3> burst;
    /// The robot that fired it: the shot passes through its shooter and strikes
    /// the soldier; null for the soldier's own shots.
    Damageable* source = nullptr;
    /// Somebody else's shot in a network game: it flies, bounces and goes off
    /// as its own, but strikes and blasts nothing.
    bool harmless = false;

    bool lobbed() const { return ammo().family == AmmoFamily::Gravity; }

    /// A shot never jumps, so only a flight past draw_snap in a tick is drawn
    /// where it ends.
    static constexpr float draw_snap = 4096.0f;

    /// Where it is drawn between the last two ticks (Interpolation).
    retroeng::Vec3 drawn_at(float alpha) const {
        return previous ? interpolation::lerp(*previous, position, alpha,
                                              draw_snap)
                        : position;
    }

    /// Whether a shot at `at` flew past `range` from `launch`, by DOS's
    /// distance (0x14d794: the largest axis and a quarter of the others), or
    /// for max_flight. DOS's shorter range (ammo +0x24, AmmoRecord::reach) is
    /// set on the pipe alone (0x123282).
    static bool spent(const retroeng::Vec3& launch, const retroeng::Vec3& at,
                      float age, float range = flight_range);

    /// DOS's steering of a locked rocket (0x123fdc): it aims at the target
    /// less its own flight over half the time to it, and turns toward that by
    /// the angle over that half time a second (at most steer_rate), keeping
    /// its speed.
    static retroeng::Vec3 steer(const retroeng::Vec3& at,
                                const retroeng::Vec3& velocity,
                                const retroeng::Vec3& target, float dt);

    /// DOS's bounce: the velocity mirrored in the surface and scaled by 2/3;
    /// it detonates instead when the bounced speed is under 50 u/s, or at most
    /// 100 u/s on a floor. `bounced` is set either way.
    static BounceOutcome bounce(const retroeng::Vec3& velocity,
                                const retroeng::Vec3& normal,
                                retroeng::Vec3& bounced);

private:
    const WeaponRecord* weapon_;
    const AmmoRecord* ammo_;
};

/// What an Effect shows: a muzzle flash, a shot's impact on a surface, an
/// explosion (a rocket's or a lobbed body's burst, a robot's, a vehicle's or a
/// breakable's death), the player's own flash (a light alone: DOS draws no
/// sprite for his shots), a robot teleporting in (its sprite in every look), or
/// the flash of a robot DOS gives none (a sprite in the enhanced look alone).
enum class EffectKind { Flash, Impact, Explosion, OwnFlash, Warp, AddedFlash };

/// Who set an Effect off: the soldier's own shot, or anything else (a robot's
/// shot, a death, a breakable, another player's shot).
enum class EffectOwner { Other, Soldier };

/// A short-lived sprite: an impact or explosion animation (every frame of
/// record 0 of an effect bank at fps) or a muzzle flash (one frame for `life`).
struct Effect {
    /// The Godot port's explosion.gd rate.
    static constexpr float fps = 24.0f;

    int bank = 0;
    int record = 0;
    retroeng::Vec3 position;
    /// The sprite's largest side in world units.
    float size = 0.0f;
    /// The ORIGINAL look's size: texels per world unit of the sprite (DOS
    /// FUN_0012420f's +0x1a / 256); 0 draws `size` as the ENHANCED look does.
    float dos_scale = 0.0f;
    float age = 0.0f;
    /// Seconds it shows; for an animation the frames' time.
    float life = 0.0f;
    bool animated = false;
    /// A muzzle flash's shot, or the shot whose impact this is (its light's
    /// colour in the enhanced look); null otherwise.
    const AmmoRecord* ammo = nullptr;
    EffectKind kind = EffectKind::Flash;
    EffectOwner owner = EffectOwner::Other;

    int frame() const {
        return animated ? static_cast<int>(age * fps) : 0;
    }
    bool done() const { return age >= life; }
};

/// An explosion (WeaponSystem::Blasts): the enhanced look's fireball, flash
/// ring of dust, sparks and lingering smoke, sized by its radius. Cosmetic: no
/// simulation reads it.
struct BlastCloud {
    /// Seconds one is kept (the smoke's life) and how many at most (the oldest
    /// go first).
    static constexpr float max_life = 4.5f;
    static constexpr int max_kept = 32;

    retroeng::Vec3 at;
    /// The blast's size (units, the radius the DOS sprite is drawn at).
    float radius = 0.0f;
    int seed = 0;
    float age = 0.0f;
};

/// Where a bullet (a hitscan shot) struck a wall, a floor or a prop
/// (WeaponSystem::Puffs): the enhanced look's dust cloud there, with sparks on
/// metal. Cosmetic: no simulation reads it.
struct BulletPuff {
    /// Seconds one is kept (the dust's life) and how many at most (the oldest
    /// go first).
    static constexpr float max_life = 1.6f;
    static constexpr int max_kept = 96;

    retroeng::Vec3 at;
    /// The struck surface's normal (unit) and the shot's way (unit).
    retroeng::Vec3 normal;
    retroeng::Vec3 incoming;
    /// Metal: sparks besides the dust (a metal map, WeaponSystem::MetalWorld).
    bool metal = false;
    /// The cloud's size factor (the shot's strength: a shotgun's is bigger).
    float scale = 1.0f;
    int seed = 0;
    float age = 0.0f;
};

/// Where a bolt struck (WeaponSystem::Impacts): the enhanced look's short
/// impact flash. Cosmetic: no simulation reads it.
struct ImpactFlash {
    /// Seconds one is kept (the longest flash), how many at most, and how far
    /// off the surface it sits.
    static constexpr float max_life = 0.5f;
    static constexpr float lift = 8.0f;
    static constexpr int max_kept = 64;

    retroeng::Vec3 at;
    const AmmoRecord* ammo = nullptr;
    /// A robot's shot (it takes the robots' light class).
    bool robot = false;
    float age = 0.0f;
};

}  // namespace skynet::weapons
