#include "render/enhanced/atmosphere.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <utility>

#include "retroeng/render/lighting.h"
#include "retroeng/render/renderer.h"
#include "core/options.h"
#include "assets/fire_sprites.h"

namespace skynet::enhanced {

using retroeng::render::Lighting;
using retroeng::render::ParticleBlend;
using retroeng::render::Renderer;

namespace {

float fract_of(float x) { return x - std::floor(x); }

float smooth_step_of(float a, float b, float x) {
    const float t = std::clamp((x - a) / (b - a), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

Vec3 wrap_of(const Vec3& v) {
    return Vec3{fract_of(v.x + 0.5f) - 0.5f, fract_of(v.y + 0.5f) - 0.5f,
                fract_of(v.z + 0.5f) - 0.5f};
}

}  // namespace

void Atmosphere::draw(Renderer& renderer, const Lighting& lighting,
                      ParticleLevel level, bool outdoor,
                      const Vec3& eye, float seconds,
                      const std::vector<SmokeSource>& sources,
                      const EffectTable* effects) {
    if (level == ParticleLevel::Off) {
        return;
    }

    // The light all around: half the sky's and half the ground's (a
    // billboard's, LookLighting::sprite_tint).
    const Vec3 ambient = (lighting.sky + lighting.ground) * 0.5f;
    level_ = level;
    effects_ = effects != nullptr ? *effects : EffectTable::current();
    draw_motes(renderer, outdoor, eye, seconds, ambient);
    draw_smoke(renderer, source_count[static_cast<int>(level)], outdoor, eye,
               seconds, ambient, sources);
}

void Atmosphere::draw_motes(Renderer& renderer, bool outdoor, const Vec3& eye,
                            float seconds, const Vec3& ambient) {
    const data::EffectRow& row = effects_.at(EffectTable::motes);
    const int count = EffectTable::count(row, level_);
    if (static_cast<int>(motes_.size()) < count) {
        motes_.resize(static_cast<std::size_t>(count));
    }

    const float box = outdoor ? outdoor_box : indoor_box;
    const Vec3 wind = outdoor ? outdoor_wind : indoor_wind;
    // Ash outdoors (grey flakes, falling), dust indoors (paler, smaller,
    // hanging).
    const float fall = outdoor ? -7.0f : -0.8f;
    const Vec3 colour =
        ((outdoor ? ambient * 2.4f + Vec3{0.012f, 0.012f, 0.012f}
                  : ambient * 2.8f + Vec3{0.01f, 0.01f, 0.01f}) *
         EffectTable::tint(row));
    const float scale = static_cast<float>(row.size);
    const float pace = static_cast<float>(row.speed);
    const float cover = static_cast<float>(row.intensity);
    int n = 0;
    for (int i = 0; i < count; ++i) {
        const Vec3 h = hash3(i, 1);
        const Vec3 g = hash3(i, 2);
        const float speed = 0.5f + g.x;
        const Vec3 drift =
            (wind * seconds * speed +
             Vec3{0.0f, fall * (0.6f + g.y) * seconds, 0.0f}) *
            pace;
        const Vec3 wobble =
            Vec3{std::sin(seconds * (0.25f + 0.4f * g.z) + h.x * 40.0f),
                 std::sin(seconds * (0.2f + 0.3f * g.x) + h.y * 40.0f) * 0.5f,
                 std::cos(seconds * (0.23f + 0.35f * g.y) + h.z * 40.0f)} *
            (outdoor ? 18.0f : 7.0f);
        const Vec3 p = h * box + drift + wobble;
        const Vec3 q = wrap_of((p - eye) / box);
        const float edge =
            std::max(std::abs(q.x), std::max(std::abs(q.y), std::abs(q.z)));
        const float fade = 1.0f - smooth_step_of(0.32f, 0.5f, edge);
        if (fade <= 0.0f) {
            continue;
        }

        const float size =
            (outdoor ? 0.5f + 0.7f * g.z : 0.3f + 0.4f * g.z) * scale;
        const float alpha =
            (outdoor ? 0.45f : 0.35f) * (0.5f + 0.5f * h.x) * fade * cover;
        Particle& particle = motes_[static_cast<std::size_t>(n++)];
        particle = Particle{};
        particle.position = eye + q * box;
        particle.size = size;
        particle.colour = Vec4{colour, alpha};
    }

    renderer.draw_particles(motes_.data(), static_cast<std::size_t>(n),
                            ParticleBlend::Alpha, 4.0f);
}

void Atmosphere::draw_smoke(Renderer& renderer, int max_sources,
                            bool outdoor, const Vec3& eye, float seconds,
                            const Vec3& ambient,
                            const std::vector<SmokeSource>& sources) {
    const data::EffectRow& row = effects_.at(EffectTable::smoke);
    const int puffs = EffectTable::count(row, level_);
    near_.clear();
    for (const SmokeSource& s : sources) {
        const float d = (s.top - eye).length();
        if (d < smoke_reach) {
            near_.emplace_back(s, d);
        }
    }

    if (near_.empty()) {
        return;
    }

    std::sort(near_.begin(), near_.end(),
              [](const auto& a, const auto& b) { return a.second < b.second; });
    const int drawn_sources =
        std::min(static_cast<int>(near_.size()), max_sources);
    const int total = drawn_sources * puffs;
    if (static_cast<int>(smoke_.size()) < total) {
        smoke_.resize(static_cast<std::size_t>(total));
        keys_.resize(static_cast<std::size_t>(total));
    }

    const Vec3 wind =
        (outdoor ? outdoor_wind : indoor_wind) * static_cast<float>(row.speed);
    const Vec3 grey = (ambient * 0.55f + Vec3{0.006f, 0.006f, 0.006f}) *
                      EffectTable::tint(row);
    const float life = static_cast<float>(row.life);
    const float scale = static_cast<float>(row.size);
    const float rise = static_cast<float>(row.rise);
    const float widen = static_cast<float>(row.spread);
    const float cover = static_cast<float>(row.intensity);
    int n = 0;
    for (int s = 0; s < drawn_sources; ++s) {
        const SmokeSource& source = near_[static_cast<std::size_t>(s)].first;
        const float h = std::clamp(source.height, 30.0f, 260.0f);
        // A fire's own phase (from its place), so neighbouring fires don't
        // puff together.
        const float phase = place_hash(source.top);
        for (int k = 0; k < puffs; ++k) {
            const float age = fract_of(
                seconds / life + (k + 0.5f * hash3(k, 4).x) / puffs + phase);
            const Vec3 j = hash3(k + s * 131, 5) * 2.0f - Vec3::one();
            const float spread = (0.15f + age * 0.6f) * h * widen;
            const Vec3 position =
                source.top +
                Vec3{j.x * spread, age * (h * 2.5f + 160.0f) * rise,
                     j.z * spread} +
                wind * (age * life * (outdoor ? 1.6f : 1.0f));
            const float size = h * (0.45f + 2.1f * age) * scale;
            const float glow = 1.0f - smooth_step_of(0.0f, 0.3f, age);
            const Vec3 colour = grey + ember_glow * glow;
            const float alpha = 0.5f * smooth_step_of(0.0f, 0.08f, age) *
                                std::pow(1.0f - age, 1.6f) * cover;
            keys_[static_cast<std::size_t>(n)] =
                -(position - eye).length_squared();
            Particle& particle = smoke_[static_cast<std::size_t>(n++)];
            particle = Particle{};
            particle.position = position;
            particle.size = size;
            particle.colour = Vec4{colour, alpha};
            particle.spin = j.y * 3.1f + age * 1.2f;
            particle.seed = 1.0f + static_cast<float>(k) +
                            static_cast<float>(s) * 17.0f;
        }
    }

    // Back to front: the farthest first.
    std::vector<std::pair<float, Particle>> order;
    order.reserve(static_cast<std::size_t>(n));
    for (int i = 0; i < n; ++i) {
        order.emplace_back(keys_[static_cast<std::size_t>(i)],
                           smoke_[static_cast<std::size_t>(i)]);
    }
    std::sort(order.begin(), order.end(),
              [](const auto& a, const auto& b) { return a.first < b.first; });
    for (int i = 0; i < n; ++i) {
        smoke_[static_cast<std::size_t>(i)] =
            order[static_cast<std::size_t>(i)].second;
    }

    renderer.draw_particles(smoke_.data(), static_cast<std::size_t>(n),
                            ParticleBlend::Alpha, 45.0f);
}

float Atmosphere::place_hash(const Vec3& at) {
    return hash3(static_cast<int>(at.x * 0.37f) ^
                     static_cast<int>(at.z * 0.71f) * 7919,
                 3)
        .x;
}

std::vector<SmokeSource> Atmosphere::sources_of(
    const std::vector<lights::LampLight>& lamps,
    const std::vector<std::pair<int, Vec3>>& drops) {
    std::vector<SmokeSource> sources;
    for (const lights::LampLight& lamp : lamps) {
        if (lamp.flicker) {
            const float h = lamp.range / lights::EmissiveLamps::fire_range_scale;
            sources.push_back(
                SmokeSource{lamp.position + Vec3{0.0f, h * 0.65f, 0.0f}, h});
        }
    }

    for (const auto& [sprite, at] : drops) {
        if (FireSprites::is_fire(sprite)) {
            sources.push_back(
                SmokeSource{at + Vec3{0.0f, 55.0f, 0.0f}, 60.0f});
        }
    }
    return sources;
}

Vec3 Atmosphere::hash3(int index, int stream) {
    std::uint32_t x = static_cast<std::uint32_t>(index) * 0x9E3779B1u ^
                      static_cast<std::uint32_t>(stream) * 0x85EBCA77u;
    const auto next = [&x]() {
        x ^= x >> 16;
        x *= 0x7FEB352Du;
        x ^= x >> 15;
        x *= 0x846CA68Bu;
        x ^= x >> 16;
        return static_cast<float>(x >> 8) / 16777216.0f;
    };
    return Vec3{next(), next(), next()};
}

Vec3 Atmosphere::wrap(const Vec3& v) { return wrap_of(v); }

float Atmosphere::fract(float x) { return fract_of(x); }

float Atmosphere::smooth_step(float a, float b, float x) {
    return smooth_step_of(a, b, x);
}

}  // namespace skynet::enhanced
