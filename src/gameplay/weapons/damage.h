#pragma once

// Port of SkyNet.Game/Weapons/Damageable.cs: what the weapons can hurt, the
// level's lookup of targets by collision owner and by free sphere, and DOS's
// radial blast (FUN_00124386, v1.01).

#include <functional>
#include <utility>
#include <vector>

#include "retroeng/core/math.h"

namespace skynet {

/// How a hit arrived: a shot or thrown item striking it, a radial blast, or
/// the pipe.
enum class DamageKind { Direct, Blast, Melee };

/// One hit: DOS damage points (the table's units; the soldier has 1000), how
/// it came and where. `scaled` is true for a direct weapon hit, which the
/// difficulty multiplies.
struct Damage {
    float points = 0.0f;
    DamageKind kind = DamageKind::Direct;
    retroeng::Vec3 point;
    bool scaled = false;
};

/// Anything the weapons can hurt: robots, destructible props and the soldier
/// himself (blasts). `centre()` is where blast distance and line of sight are
/// measured to. A target is struck by a ray either through the collision world
/// (it registers the collision owner its triangles carry,
/// DamageTargets::register_owner) or, with a positive `radius()`, as a sphere
/// (actors that are not in the static world).
class Damageable {
public:
    virtual ~Damageable() = default;

    virtual retroeng::Vec3 centre() const = 0;
    /// The sphere a ray or a flying shot tests; 0: struck only through its
    /// collision owner.
    virtual float radius() const = 0;
    virtual bool alive() const = 0;
    virtual void take_damage(const Damage& damage) = 0;

    /// What a blast adds to its distance before the falloff (Blast::damage).
    virtual float blast_pad() const;
    /// Where a blast measures its distance to: a robot's or record's origin,
    /// else the centre.
    virtual retroeng::Vec3 blast_origin() const { return centre(); }
    /// How far the soldier's eye has sunk under its standing 75 (crouching);
    /// 0 for anything else.
    virtual float crouch() const { return 0.0f; }
    /// The whole a part belongs to (a robot's segment: its robot): a shot
    /// passes through its shooter's own parts.
    virtual const Damageable* body() const { return this; }
    /// Where a unit ray first meets the target within `max`; by default its
    /// sphere.
    virtual bool ray(const retroeng::Vec3& origin,
                     const retroeng::Vec3& direction, float max,
                     float& distance) const;
    /// The normal of what a unit ray struck within `max`, facing the ray;
    /// by default straight back along it.
    virtual retroeng::Vec3 hit_normal(const retroeng::Vec3& origin,
                                      const retroeng::Vec3& direction,
                                      float max) const;
};

/// The targets of a level: by collision owner (map entity file offset,
/// Hit::owner) and as free spheres. The weapons look targets up here; whoever
/// owns a target adds and removes it. The owner list keeps insertion order, as
/// the C# dictionary does in practice.
class DamageTargets {
public:
    /// Every target, owners first, each once.
    std::vector<Damageable*> all() const;
    /// Owners plus spheres, as the C# Count counts them.
    int count() const;

    /// A target struck through the collision world: triangles of `owner` are
    /// it.
    void register_owner(int owner, Damageable* target);
    /// A target struck as its sphere (radius()).
    void add(Damageable* target);

    void remove(Damageable* target);
    void unregister_owner(int owner);

    /// The live target registered under `owner`, or null.
    Damageable* by_owner(int owner) const;
    /// The owner key a target was registered under, or -1.
    int owner_of(const Damageable* target) const;

    /// The nearest live sphere target along the ray within `max`; `distance`
    /// is its entry distance (max when none).
    Damageable* ray_spheres(const retroeng::Vec3& origin,
                             const retroeng::Vec3& direction, float max,
                             float& distance,
                             Damageable* ignore = nullptr) const;

    /// Entry distance of a unit ray into a sphere (0 when it starts inside).
    static bool ray_sphere(const retroeng::Vec3& origin,
                           const retroeng::Vec3& direction,
                           const retroeng::Vec3& centre, float radius,
                           float& distance);

private:
    std::vector<std::pair<int, Damageable*>> by_owner_;
    std::vector<Damageable*> spheres_;
};

/// The terrain's height at world x, z (outdoors); empty: indoors.
using GroundHeight = std::function<float(float, float)>;

/// DOS's radial blast (FUN_00124386, v1.01): strength S, radius R = clamp(S, 5,
/// 500), damage(d) = S*(R - d + pad)/R, dealt only when at least S/2 and with
/// a clear line of sight.
class Blast {
public:
    /// The distance pad of a soldier or robot (0x28 in FUN_00124886); a map
    /// record pads with its model's radius instead (Damageable::blast_pad).
    static constexpr float pad = 40.0f;
    /// A shot's explosion steps this far back along its flight from the hit
    /// (0x12344b, -0x32).
    static constexpr float step_back = 50.0f;
    /// Outdoors it stays this far over the terrain (0x12347e, ground - 8 in
    /// DOS's Y down).
    static constexpr float over_ground = 8.0f;

    static float radius(float strength);
    /// The points a blast of `strength` deals at `distance`; 0 below S/2.
    static float damage(float strength, float distance, float pad = Blast::pad);
    /// How far a blast reaches (where it drops to S/2): R/2 + pad.
    static float reach(float strength, float pad = Blast::pad);

    /// Where a shot's explosion sits (DOS v1.01 0x12344b-0x123486, issue
    /// #36): step_back back along `velocity` from `hit`, then outdoors at
    /// least over_ground over the terrain. A satchel dropped onto a floor goes
    /// off 50 over it.
    static retroeng::Vec3 placement(const retroeng::Vec3& hit,
                                    const retroeng::Vec3& velocity,
                                    const GroundHeight& ground);
};

}  // namespace skynet
