#pragma once

// Port of SkyNet.Game/Enhanced/EffectPreview.cs (a9e667cc): one effect of EffectTable
// shown on its own at a point, drawn by the game's own effect code with a given
// row (the editor's live preview of an unsaved edit). The effects are functions
// of their age, so spawning sets the place and age 0, advancing moves the age
// on (a one-off effect loops after duration()), drawing queues the particles.
//
//   spawn("explosion", at) --> advance(dt) per frame --> draw(renderer, row, eye)
//                                                          |
//                        FireFlames / Atmosphere / ImpactEffects
//
// Nothing needs the GPU: draw() only calls the renderer's particle queues, and
// nothing at all without its lighting (the enhanced look's).

#include <string>
#include <string_view>
#include <vector>

#include "retroeng/core/math.h"
#include "retroeng/render/lighting.h"
#include "render/enhanced/atmosphere.h"
#include "render/enhanced/fire_flames.h"
#include "render/enhanced/impact_effects.h"
#include "core/options.h"
#include "gameplay/weapons/impact_pieces.h"

namespace retroeng::render {
class Renderer;
}

namespace skynet::data {
struct EffectRow;
}

namespace skynet::enhanced {

using retroeng::Vec3;

class EffectTable;

class EffectPreview {
public:
    /// The preview's size (units): a fire's height, a blast's radius, a smoke
    /// source's height.
    static constexpr float default_scale = 120.0f;

    /// The preview's seed (its pieces).
    static constexpr int seed = 7;
    /// The pieces a sparks preview throws.
    static constexpr int preview_pieces = 10;

    EffectPreview();

    /// The effect shown (a name of EffectTable::names()).
    const std::string& effect() const { return effect_; }
    /// Where it is (a fire's foot, a blast's centre).
    const Vec3& at() const { return at_; }
    /// Seconds since spawn() (looped for a one-off effect).
    float age() const { return age_; }
    /// The effect's size (units, default_scale).
    float scale = default_scale;

    /// How long a one-off effect lasts before it starts again (seconds); a
    /// lasting one (fire, smoke, motes) infinity.
    static float duration(std::string_view effect);

    /// Starts `effect` at `at`, age 0. Throws std::out_of_range for a name not
    /// in EffectTable::names().
    void spawn(std::string_view effect, const Vec3& at);

    /// Moves the effect on by `seconds`; a one-off one starts again past its
    /// duration().
    void advance(float seconds);

    /// Queues the effect seen from `eye` as `row` says (its effect must be
    /// effect()'s, else std::invalid_argument), the other effects as
    /// EffectTable::current(), lit by `lighting` (a view target's own; null:
    /// the renderer's). Nothing without a lighting (the enhanced look's).
    void draw(retroeng::render::Renderer& renderer, const data::EffectRow& row,
              const Vec3& eye,
              ParticleLevel level = ParticleLevel::High,
              const retroeng::render::Lighting* lighting = nullptr);

private:
    // Smoke from a source at at_ (indoors: no horizon), or the smoke columns
    // round at_ (outdoors, past a far clip set so at_ lies on it); the motes
    // only for themselves.
    void draw_air(retroeng::render::Renderer& renderer,
                  const retroeng::render::Lighting& lighting,
                  EffectTable& effects, const Vec3& eye,
                  ParticleLevel level);

    FireFlames fire_;
    Atmosphere atmosphere_;
    ImpactEffects impacts_;
    std::vector<weapons::ImpactPieces::Piece> pieces_;

    std::string effect_;
    Vec3 at_;
    float age_ = 0.0f;
};

}  // namespace skynet::enhanced
