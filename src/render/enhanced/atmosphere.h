#pragma once

// Port of SkyNet.Game/Enhanced/Atmosphere.cs: the enhanced look's air
// (ENHANCED OPTIONS' PARTICLES): dust motes and ash drifting round the eye,
// and smoke rising from the fires and burning wrecks, as the renderer's soft
// particles (one instanced draw per kind). Everything is a function of the
// animation clock, nothing is simulated or kept: a frozen clock draws the same
// frame.
//
//   motes: a box of hashed points round the eye, each drifting by the wind and
//          its own wobble, wrapped back into the box (faded at its faces)
//   smoke: per fire, puffs on a loop of SmokeLife seconds: born small at the
//          flame's top (lit by it), rising, swelling, drifting downwind,
//          thinning out

#include <optional>
#include <utility>
#include <vector>

#include "retroeng/core/math.h"
#include "retroeng/render/particle.h"
#include "retroeng/render/shade.h"

#include "render/enhanced/effect_table.h"
#include "world/lights/emissive_lamps.h"

namespace retroeng::render {
struct Lighting;
class Renderer;
}  // namespace retroeng::render

namespace skynet {
enum class ParticleLevel;
}

namespace skynet::enhanced {

using retroeng::Vec3;
using retroeng::Vec4;
using retroeng::render::Particle;

/// A place smoke rises from: the top of a flame, and how tall the fire is
/// (units).
struct SmokeSource {
    Vec3 top;
    float height = 0.0f;
};

class Atmosphere {
public:
    /// Motes round the eye per level (Off, Low, High).
    static constexpr int mote_count[3] = {0, 110, 280};
    /// Puffs per fire and the fires that smoke at once (the nearest) per
    /// level.
    static constexpr int puffs_per_source[3] = {0, 8, 16};
    static constexpr int source_count[3] = {0, 8, 24};
    /// Fires farther than this from the eye (units) don't smoke.
    static constexpr float smoke_reach = 2600.0f;
    /// A puff's life (seconds).
    static constexpr float smoke_life = 6.0f;
    /// The motes' box round the eye, outdoors and indoors (units across).
    static constexpr float outdoor_box = 900.0f;
    static constexpr float indoor_box = 520.0f;
    /// The wind outdoors and the draught indoors (units a second).
    static constexpr Vec3 outdoor_wind{16.0f, 0.0f, 7.0f};
    static constexpr Vec3 indoor_wind{2.5f, 0.0f, 1.5f};
    /// A flame's colour on the smoke it has just made (linear).
    static constexpr Vec3 ember_glow{0.42f, 0.17f, 0.05f};

    /// Queues this frame's motes and smoke (nothing at ParticleLevel::Off).
    /// `lighting` is the enhanced look's light: the motes and smoke take its
    /// light all around.
    void draw(retroeng::render::Renderer& renderer,
              const retroeng::render::Lighting& lighting,
              ParticleLevel level, bool outdoor, const Vec3& eye,
              float seconds, const std::vector<SmokeSource>& sources,
              const EffectTable* effects = nullptr);

    /// The smoke sources of a map: its fire lamps (the flame's light sits at
    /// its base + 0.35 of its height, and its range is 9 times the height,
    /// clamped: EmissiveLamps::fires), and the burning sprites dropped by
    /// destruction (their foot; FireSprites::is_fire).
    static std::vector<SmokeSource> sources_of(
        const std::vector<lights::LampLight>& lamps,
        const std::vector<std::pair<int, Vec3>>& drops);

    /// Three hashed values in [0, 1) of an index and a stream.
    static Vec3 hash3(int index, int stream);

private:
    void draw_motes(retroeng::render::Renderer& renderer, bool outdoor,
                    const Vec3& eye, float seconds, const Vec3& ambient);
    void draw_smoke(retroeng::render::Renderer& renderer, int max_sources,
                    bool outdoor, const Vec3& eye, float seconds,
                    const Vec3& ambient,
                    const std::vector<SmokeSource>& sources);

    /// A place's hash in [0, 1) (a fire's phase).
    static float place_hash(const Vec3& at);

    static Vec3 wrap(const Vec3& v);
    static float fract(float x);
    static float smooth_step(float a, float b, float x);

    std::vector<Particle> motes_;
    std::vector<Particle> smoke_;
    std::vector<float> keys_;
    std::vector<std::pair<SmokeSource, float>> near_;
    ParticleLevel level_ = ParticleLevel::Off;
    EffectTable effects_ = EffectTable::defaults();
};

}  // namespace skynet::enhanced
