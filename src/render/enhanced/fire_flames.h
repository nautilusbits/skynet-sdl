#pragma once

// Port of SkyNet.Game/Enhanced/FireFlames.cs: the enhanced look's fires. Where
// the original look draws a DOS fire sprite, a flame of tongues stands in a
// volume: each tongue three upright sheets of rising noise crossed about its
// axis and fixed in the world (ParticleShape::Flame with an axis, added to the
// scene). Walked around, the tongues shift against each other and no card
// turns with the eye. Its brightness follows its lamp's flicker
// (EmissiveLamps::flicker_scale); embers rise out of it. The smoke over it is
// Atmosphere's. Only the shapes are kept (made again when the fires change):
// a frozen clock draws the same frame.
//
//   per fire (from above):   .  \|/      tongue 0 in the middle, the tallest;
//                          \|/ -+-      the others on a ring round it (its own
//                          -+- /|\  .    angle and height per fire), shorter;
//                          /|\          each tongue: sheets at a, a+60, a+120
//                                       (a by its seed), each as bright as it
//                                       faces the eye (cos^2; the three sum to
//                                       1.5)
//   embers: on a loop of ember_life seconds, born in the flame, rising,
//           drifting downwind, wobbling, cooling (short streaks along their way)

#include <cstdint>
#include <optional>
#include <utility>
#include <vector>

#include "retroeng/core/math.h"
#include "retroeng/render/particle.h"
#include "formats/bytes.h"
#include "core/options.h"

namespace retroeng::render {
class Renderer;
}

namespace skynet::data {
struct EffectRow;
}

namespace skynet::enhanced {

class EffectTable;

using retroeng::Vec3;

/// A fire's flame in the enhanced look: the foot of the flame, its size (units),
/// the flicker's phase (the same as its lamp's, EmissiveLamps::phase_of) and a
/// seed for its shape.
struct FireFlame {
    Vec3 base;
    float width = 0.0f;
    float height = 0.0f;
    float phase = 0.0f;
    float seed = 0.0f;
};

/// How the enhanced look draws a sprite under its flames
/// (FireFlames::sprite_look): as DOS does, its painted flames cut out
/// (FireFlames::mask_palette), or not at all.
enum class FireSpriteLook { Dos, Masked, Hidden };

class FireFlames {
public:
    /// Tongues per fire at PARTICLES OFF (none: the DOS sprite), LOW, HIGH.
    static constexpr int tongues[3] = {0, 3, 5};
    /// Sheets per tongue, crossed at 180 / sheets about its axis.
    static constexpr int sheets = 3;
    /// Embers per fire and the fires that throw them (the nearest) per level.
    static constexpr int embers_per_fire[3] = {0, 5, 12};
    static constexpr int ember_fires[3] = {0, 8, 16};
    /// Fires farther than this (units) throw no embers.
    static constexpr float ember_reach = 2400.0f;
    /// An ember's life (seconds).
    static constexpr float ember_life = 2.4f;
    /// A flame's brightness (linear) at full flicker.
    static constexpr float brightness = 1.5f;
    /// The ring the outer tongues stand on (its radius over the flame's width).
    static constexpr float ring = 0.28f;
    /// The ember's colour (linear, added).
    static constexpr Vec3 ember_colour{3.2f, 1.1f, 0.22f};

    /// A palette (RGBA8, 256 entries) with its fire colours cut out (alpha 0:
    /// clear in the enhanced look's colour textures): a burning barrel's,
    /// camp fire's or wreck's sprite drawn through it keeps its body and loses
    /// its painted flames. A fire colour is bright, red over green over blue,
    /// and saturated.
    static std::vector<std::uint8_t> mask_palette(
        skynet::formats::ByteSpan rgba);

    /// Whether a palette colour (0-255) is a flame's: bright, R >= G > B, R - B
    /// at least half of R.
    static bool is_fire_colour(int r, int g, int b);

    /// Whether the enhanced look draws `sprite` as a flame alone; a burning
    /// barrel keeps its sprite, its painted flames cut out, under the flame. A
    /// camp fire's or a wreck's flames are drawn in dark reds too, which the
    /// mask leaves: their ragged DOS flame would show behind the new one.
    static bool replaces(int sprite);

    /// Whether the enhanced look burns its flames at `particles`: PARTICLES OFF
    /// keeps the DOS fire sprites, as it keeps the DOS impacts.
    static bool burns(ParticleLevel particles);

    /// How the enhanced look draws a map's or a drop's `sprite` at `particles`
    /// (its flames on: the level's Flames).
    static FireSpriteLook sprite_look(int sprite,
                                      ParticleLevel particles);

    /// The flame of a fire sprite standing on `foot`, `width` x `height` units
    /// (nullopt: not a fire), shaped by its kind as its lamp is
    /// (EmissiveLamps::fires): a camp fire's and a wreck's lower, a barrel's on
    /// its top.
    static std::optional<FireFlame> of(int sprite, const Vec3& foot,
                                       float width, float height, int seed);

    /// Queues the flames and their embers (the enhanced look only: the
    /// renderer queues nothing without its lighting), drawn as `effects` says
    /// (null: EffectTable::current()).
    void draw(retroeng::render::Renderer& renderer,
              const std::vector<FireFlame>& fires, ParticleLevel level,
              const Vec3& eye, float seconds, bool outdoor,
              const EffectTable* effects = nullptr);

private:
    /// A sheet's parts the clock does not move: made once per set of fires
    /// (shape()), so a frame does no trigonometry per tongue.
    struct Sheet {
        Vec3 foot;
        float width = 0.0f;
        /// The fire's height times the tongue's share (before the flicker).
        float height = 0.0f;
        /// The tongue's share of the glow (1 in the middle, 0.7 round it).
        float glow = 0.0f;
        float spin = 0.0f;
        float seed = 0.0f;
        Vec3 axis;
        /// The fire it belongs to (fires' index).
        int fire = 0;
    };

    /// A fire's flicker phase as sines, so a frame's flicker is a few
    /// multiplications (sin(a + p) = sin a cos p + cos a sin p).
    struct Phase {
        float cos1 = 1.0f;
        float sin1 = 0.0f;
        float cos2 = 1.0f;
        float sin2 = 0.0f;
    };

    /// The sheets of `fires` at `tongue_count` tongues and their particles'
    /// fixed parts, unless already made.
    void shape(const std::vector<FireFlame>& fires, int tongue_count,
               const data::EffectRow& row);

    void draw_embers(retroeng::render::Renderer& renderer,
                     const std::vector<FireFlame>& fires,
                     ParticleLevel level, const Vec3& eye,
                     float seconds, bool outdoor,
                     const data::EffectRow& row);

    static float fract(float x);
    static float smooth_step(float a, float b, float x);

    std::vector<retroeng::render::Particle> flames_;
    std::vector<Sheet> sheets_;
    std::vector<Phase> phases_;
    std::vector<float> flickers_;
    /// What sheets_ were made from.
    std::vector<FireFlame> shaped_fires_;
    int shaped_tongues_ = -1;
    double shaped_size_ = 0.0;
    double shaped_spread_ = 0.0;
    std::vector<retroeng::render::Particle> embers_;
    std::vector<std::pair<FireFlame, float>> near_;
};

}  // namespace skynet::enhanced
