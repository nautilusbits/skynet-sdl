#pragma once

// Port of SkyNet.Game/Enhanced/ImpactEffects.cs: the enhanced look's weapon
// effects as particles, drawn as EffectTable says: the explosions, the bullet
// strikes and the impact pieces' sparks. GPU-free: the weapons' view
// (WeaponRenderer) and the editor's preview (EffectPreview) queue them.
//
//   blast  0 - 0.2 s    white-hot core (added)
//          0 - 0.85 s   fireball: rising-noise quads swelling to ~1.4 R
//          0 - 1.6 s    a ring of dust blown out along the ground to ~1.3 R
//          0 - 0.9 s    sparks and debris thrown up and out, falling
//          0.1 - 4.5 s  dark smoke rising and drifting downwind
//   puff   a small cloud of dust off the surface; on metal a burst of sparks
//   piece  a hot streak behind each piece in flight, and more thrown off it

#include <vector>

#include "retroeng/core/math.h"
#include "retroeng/render/particle.h"
#include "core/options.h"
#include "gameplay/weapons/impact_pieces.h"
#include "gameplay/weapons/impact_poses.h"

namespace retroeng::render {
class Renderer;
}

namespace skynet::enhanced {

class EffectTable;

using retroeng::Vec3;

class ImpactEffects {
public:
    /// Per explosion at PARTICLES LOW, HIGH: fireball quads, dust in the ring,
    /// sparks and debris, smoke puffs.
    static constexpr int blast_fire[3] = {0, 7, 11};
    static constexpr int blast_ring[3] = {0, 8, 16};
    static constexpr int blast_sparks[3] = {0, 12, 28};
    static constexpr int blast_smoke[3] = {0, 6, 12};
    /// The fireball's life, the sparks' and the dust ring's (seconds).
    static constexpr float fireball_life = 0.85f;
    static constexpr float blast_spark_life = 0.9f;
    static constexpr float ring_life = 1.6f;

    /// Dust puffs per bullet strike (PARTICLES LOW, HIGH) and sparks per strike
    /// on metal.
    static constexpr int puff_dust[3] = {0, 4, 7};
    static constexpr int puff_sparks[3] = {0, 4, 8};
    /// A strike's sparks fly this long (seconds).
    static constexpr float puff_spark_life = 0.35f;

    /// A spark's colour (linear, added) and how long a piece throws them
    /// (seconds).
    static constexpr Vec3 spark_colour{4.2f, 2.1f, 0.6f};
    static constexpr float spark_time = 0.45f;
    /// Sparks thrown off each flying piece besides its own streak
    /// (PARTICLES OFF, LOW, HIGH).
    static constexpr int thrown_sparks[3] = {0, 0, 2};

    /// The explosions (WeaponSystem::blasts), sized by their radius R (a
    /// grenade's under a rocket's under a big robot's or a vehicle's), in the
    /// light all around `ambient`. All hashed from the blast: nothing kept, a
    /// frozen clock draws the same frame. The flash light is the effect's
    /// (GameLights::explosion_light).
    void draw_blasts(retroeng::render::Renderer& renderer,
                     const std::vector<weapons::BlastPose>& blasts,
                     ParticleLevel level, const Vec3& ambient,
                     const EffectTable& effects);

    /// The bullet strikes (WeaponSystem::puffs): a small cloud of dust blown
    /// off the surface, swelling, drifting up and thinning out; on metal a
    /// burst of sparks first, thrown off the surface and falling. All hashed
    /// from the strike: nothing kept.
    void draw_puffs(retroeng::render::Renderer& renderer,
                    const std::vector<weapons::PuffPose>& puffs,
                    ParticleLevel level, const Vec3& ambient,
                    const EffectTable& effects);

    /// The impact pieces' sparks: a hot streak behind each piece in flight for
    /// its first life (spark_time) seconds, and more thrown off it (hashed
    /// from its slot), falling; nothing is kept.
    void draw_sparks(retroeng::render::Renderer& renderer,
                     const std::vector<weapons::ImpactPieces::Piece>& slots,
                     ParticleLevel level,
                     const EffectTable& effects);

private:
    std::vector<retroeng::render::Particle> blast_alpha_;
    std::vector<retroeng::render::Particle> blast_add_;
    std::vector<retroeng::render::Particle> dust_;
    std::vector<retroeng::render::Particle> sparks_;
};

}  // namespace skynet::enhanced
