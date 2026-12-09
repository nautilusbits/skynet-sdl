#include "render/enhanced/fire_flames.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <optional>

#include "retroeng/render/renderer.h"
#include "render/enhanced/atmosphere.h"
#include "render/enhanced/effect_table.h"
#include "world/lights/emissive_lamps.h"
#include "assets/fire_sprites.h"

namespace skynet::enhanced {

using retroeng::Vec3;
using retroeng::Vec4;
using retroeng::render::Particle;
using retroeng::render::ParticleBlend;
using retroeng::render::ParticleShape;
using retroeng::render::Renderer;

namespace {

constexpr float pi = 3.14159265358979323846f;
constexpr float tau = 2.0f * 3.14159265358979323846f;

}  // namespace

std::vector<std::uint8_t> FireFlames::mask_palette(
    skynet::formats::ByteSpan rgba) {
    std::vector<std::uint8_t> mask(rgba.begin(), rgba.end());
    for (std::size_t i = 0; i + 3 < mask.size(); i += 4) {
        const int r = mask[i];
        const int g = mask[i + 1];
        const int b = mask[i + 2];
        if (is_fire_colour(r, g, b)) {
            mask[i + 3] = 0;
        }
    }
    return mask;
}

bool FireFlames::is_fire_colour(int r, int g, int b) {
    return r >= 170 && r >= g && g > b && (r - b) * 2 >= r;
}

bool FireFlames::replaces(int sprite) {
    const auto& fires = FireSprites::kinds();
    const auto found = fires.find(sprite);
    return FireSprites::is_fire(sprite) &&
           (found == fires.end() ||
            found->second.first != FireKind::Barrel);
}

bool FireFlames::burns(ParticleLevel particles) {
    return particles != ParticleLevel::Off;
}

FireSpriteLook FireFlames::sprite_look(int sprite,
                                       ParticleLevel particles) {
    if (!FireSprites::is_fire(sprite) || !burns(particles)) {
        return FireSpriteLook::Dos;
    }

    return replaces(sprite) ? FireSpriteLook::Hidden : FireSpriteLook::Masked;
}

std::optional<FireFlame> FireFlames::of(int sprite, const Vec3& foot,
                                        float width, float height, int seed) {
    if (!FireSprites::is_fire(sprite)) {
        return std::nullopt;
    }

    FireKind kind = FireKind::Flame;
    float h_scale = 1.0f;
    const auto& fires = FireSprites::kinds();
    const auto found = fires.find(sprite);
    if (found != fires.end()) {
        kind = found->second.first;
        h_scale = found->second.second;
    }

    float h = height * h_scale;
    float w = width * 0.9f;
    float lift = 0.0f;
    switch (kind) {
        case FireKind::Camp:
            h *= 0.8f;
            w *= 0.8f;
            break;
        case FireKind::Wreck:
            h *= 0.9f;
            break;
        case FireKind::Barrel:
            lift = h * 0.5f;
            h *= 0.7f;
            w *= 0.6f;
            break;
        case FireKind::Flame:
            break;
    }

    FireFlame flame;
    flame.base = foot + Vec3{0.0f, lift, 0.0f};
    flame.width = w;
    flame.height = h;
    flame.phase = lights::EmissiveLamps::phase_of(seed);
    flame.seed =
        static_cast<float>((static_cast<std::uint32_t>(seed) * 2654435761u) %
                           997u) /
        97.0f;
    return flame;
}

void FireFlames::draw(Renderer& renderer,
                      const std::vector<FireFlame>& fires,
                      ParticleLevel level, const Vec3& eye,
                      float seconds, bool outdoor,
                      const EffectTable* effects) {
    if (fires.empty()) {
        return;
    }

    std::optional<EffectTable> owned;
    if (effects == nullptr) {
        owned = EffectTable::current();
        effects = &*owned;
    }

    const data::EffectRow& row = effects->at(EffectTable::fire);
    const int tongue_count = EffectTable::count(row, level);
    if (tongue_count == 0) {
        return;
    }

    shape(fires, tongue_count, row);

    // The noise's clock, wrapped before the shader's hash loses its fraction.
    const float clock = std::fmod(seconds, 600.0f) * static_cast<float>(row.speed);
    const float size = static_cast<float>(row.size);
    const float flickers = static_cast<float>(row.flicker);
    const Vec3 light = EffectTable::light(row);

    // Each fire's flicker (EmissiveLamps::flicker_scale): the clock's sines
    // once, each fire's phase from its sines. The row's flicker scales the
    // swing round 1 (0: steady).
    const float slow = seconds * 9.3f;
    const float fast = seconds * 23.7f;
    const float slow_sin = std::sin(slow);
    const float slow_cos = std::cos(slow);
    const float fast_sin = std::sin(fast);
    const float fast_cos = std::cos(fast);
    flickers_.resize(fires.size());
    for (std::size_t i = 0; i < fires.size(); ++i) {
        const Phase& p = phases_[i];
        const float scale = 0.82f +
                            0.12f * (slow_sin * p.cos1 + slow_cos * p.sin1) +
                            0.06f * (fast_sin * p.cos2 + fast_cos * p.sin2);
        flickers_[i] = scale / 0.82f * flickers + (1.0f - flickers);
    }

    // A sheet's share: the three of a tongue sum to 1.5 times one facing the
    // eye.
    constexpr float sheet_share = 2.0f / 3.0f;
    int n = 0;
    for (const Sheet& sheet : sheets_) {
        const auto fire = static_cast<std::size_t>(sheet.fire);
        const float flicker = flickers_[fire];
        const float h = sheet.height * (0.94f + 0.06f * flicker) * size;
        const float glow = brightness * flicker * sheet.glow * sheet_share;

        // The rest of the particle stands as shape() made it.
        Particle& particle = flames_[static_cast<std::size_t>(n++)];
        particle.position.y = sheet.foot.y + h * 0.5f;
        particle.colour = Vec4{light * glow, 1.0f};
        particle.spin = clock * sheet.spin + fires[fire].phase;
        particle.stretch = h / std::max(sheet.width, 1e-3f);
    }

    renderer.draw_particles(flames_.data(), static_cast<std::size_t>(n),
                            ParticleBlend::Add, 14.0f);
    draw_embers(renderer, fires, level, eye, seconds, outdoor,
                effects->at(EffectTable::embers));
}

void FireFlames::shape(const std::vector<FireFlame>& fires, int tongue_count,
                       const data::EffectRow& row) {
    const auto same = [](const FireFlame& a, const FireFlame& b) {
        return a.base == b.base && a.width == b.width &&
               a.height == b.height && a.phase == b.phase && a.seed == b.seed;
    };
    if (tongue_count == shaped_tongues_ && row.size == shaped_size_ &&
        row.spread == shaped_spread_ &&
        std::equal(fires.begin(), fires.end(), shaped_fires_.begin(),
                   shaped_fires_.end(), same)) {
        return;
    }

    shaped_fires_ = fires;
    shaped_tongues_ = tongue_count;
    shaped_size_ = row.size;
    shaped_spread_ = row.spread;
    sheets_.clear();
    phases_.clear();

    const float size = static_cast<float>(row.size);
    const float spread = static_cast<float>(row.spread);
    for (std::size_t i = 0; i < fires.size(); ++i) {
        const FireFlame& f = fires[i];
        phases_.push_back(Phase{std::cos(f.phase), std::sin(f.phase),
                                std::cos(f.phase * 2.0f),
                                std::sin(f.phase * 2.0f)});
        const int seed = static_cast<int>(f.seed * 97.0f);
        for (int t = 0; t < tongue_count; ++t) {
            // Tongue 0 in the middle; the others round it, each at its own
            // angle, distance and height.
            const Vec3 j = Atmosphere::hash3(t + seed * 7, 12);
            Vec3 place = Vec3::zero();
            if (t > 0) {
                const float angle =
                    tau * ((static_cast<float>(t) - 1.0f) /
                               static_cast<float>(tongue_count - 1) +
                           j.x * 0.25f + f.seed);
                const float radius =
                    f.width * ring * (0.7f + 0.5f * j.y) * spread;
                place = Vec3{std::cos(angle) * radius, 0.0f,
                             std::sin(angle) * radius};
            }

            Sheet sheet;
            sheet.foot = f.base + place;
            sheet.width =
                f.width * (t == 0 ? 0.75f : 0.42f + 0.12f * j.z) * size;
            sheet.height = f.height * (t == 0 ? 1.15f : 0.65f + 0.35f * j.z);
            sheet.glow = t == 0 ? 1.0f : 0.7f;
            sheet.fire = static_cast<int>(i);
            const float turn = tau * j.z;
            for (int k = 0; k < sheets; ++k) {
                const float a = turn + pi * static_cast<float>(k) / sheets;
                sheet.spin = 1.0f + 0.11f * static_cast<float>(k) +
                             0.07f * static_cast<float>(t);
                sheet.seed = f.seed + static_cast<float>(k) * 1.618f +
                             static_cast<float>(t) * 2.414f;
                sheet.axis = Vec3{std::cos(a), 0.0f, std::sin(a)};
                sheets_.push_back(sheet);
            }
        }
    }

    // The particles' parts the clock does not move.
    flames_.assign(sheets_.size(), Particle{});
    for (std::size_t i = 0; i < sheets_.size(); ++i) {
        const Sheet& sheet = sheets_[i];
        Particle& particle = flames_[i];
        particle.position = sheet.foot;
        particle.size = sheet.width;
        particle.seed = sheet.seed;
        particle.shape = ParticleShape::Flame;
        particle.axis = sheet.axis;
    }
}

void FireFlames::draw_embers(Renderer& renderer,
                             const std::vector<FireFlame>& fires,
                             ParticleLevel level, const Vec3& eye,
                             float seconds, bool outdoor,
                             const data::EffectRow& row) {
    const int per = EffectTable::count(row, level);
    if (per == 0) {
        return;
    }

    near_.clear();
    for (const FireFlame& f : fires) {
        const float d = retroeng::distance(f.base, eye);
        if (d < ember_reach) {
            near_.emplace_back(f, d);
        }
    }

    std::sort(near_.begin(), near_.end(),
              [](const std::pair<FireFlame, float>& a,
                 const std::pair<FireFlame, float>& b) {
                  return a.second < b.second;
              });
    const int count = std::min(static_cast<int>(near_.size()),
                               ember_fires[static_cast<int>(level)]);
    const std::size_t total = static_cast<std::size_t>(count) *
                              static_cast<std::size_t>(per);
    if (embers_.size() < total) {
        embers_.resize(total);
    }

    const Vec3 wind = outdoor ? Atmosphere::outdoor_wind
                              : Atmosphere::indoor_wind;
    const float ember_span = static_cast<float>(row.life);
    const float size = static_cast<float>(row.size);
    const float spread = static_cast<float>(row.spread);
    const Vec3 colour = ember_colour * EffectTable::light(row);
    int n = 0;
    for (int s = 0; s < count; ++s) {
        const FireFlame& f = near_[static_cast<std::size_t>(s)].first;
        const float rise = f.height * 1.9f / ember_span *
                           static_cast<float>(row.speed);
        for (int k = 0; k < per; ++k) {
            const Vec3 j = Atmosphere::hash3(
                k + static_cast<int>(f.seed * 97.0f) * 31, 11);
            const float life = ember_span * (0.6f + 0.5f * j.z);
            const float age = fract(seconds / life + j.x + f.phase);
            const float t = age * life;
            const Vec3 wobble =
                Vec3{std::sin(t * 3.1f + j.y * 20.0f), 0.0f,
                     std::cos(t * 2.7f + j.x * 20.0f)} *
                (f.width * 0.12f * age) * spread;
            const Vec3 start{(j.y - 0.5f) * f.width * 0.5f * spread,
                             f.height * 0.25f,
                             (j.z - 0.5f) * f.width * 0.5f * spread};
            const float speed = rise * (0.7f + 0.6f * j.y);
            const Vec3 velocity =
                Vec3{0.0f, speed * (1.0f - 0.35f * age), 0.0f} +
                wind * 1.4f;
            const Vec3 position =
                f.base + start +
                Vec3{0.0f, speed * t * (1.0f - 0.17f * age), 0.0f} +
                wind * (1.4f * t) + wobble;
            float heat = std::pow(1.0f - age, 1.5f) *
                         smooth_step(0.0f, 0.06f, age);
            // Twinkling as it turns.
            heat *= 0.7f + 0.3f * std::sin(t * 17.0f + j.x * 40.0f);

            Particle& particle = embers_[static_cast<std::size_t>(n++)];
            particle = Particle{};
            particle.position = position;
            particle.size = (1.1f + 0.9f * j.z) * size;
            particle.colour = Vec4{colour, std::max(heat, 0.0f)};
            particle.shape = ParticleShape::Streak;
            particle.axis = velocity * 0.05f;
        }
    }

    renderer.draw_particles(embers_.data(), static_cast<std::size_t>(n),
                            ParticleBlend::Add, 6.0f);
}

float FireFlames::fract(float x) { return x - std::floor(x); }

float FireFlames::smooth_step(float a, float b, float x) {
    const float t = std::clamp((x - a) / (b - a), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

}  // namespace skynet::enhanced
