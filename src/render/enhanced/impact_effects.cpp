#include "render/enhanced/impact_effects.h"

#include <algorithm>
#include <cmath>
#include <cstddef>

#include "retroeng/core/math.h"
#include "retroeng/render/renderer.h"
#include "render/enhanced/atmosphere.h"
#include "render/enhanced/effect_table.h"
#include "gameplay/weapons/projectile.h"

namespace skynet::enhanced {

using retroeng::Vec3;
using retroeng::Vec4;
using retroeng::render::Particle;
using retroeng::render::ParticleBlend;
using retroeng::render::ParticleShape;
using retroeng::render::Renderer;

namespace {

constexpr float tau = 2.0f * 3.14159265358979323846f;

/// C# Vector3.Reflect(v, n): v - 2 * dot(v, n) * n (n a unit normal).
Vec3 reflect(const Vec3& v, const Vec3& normal) {
    return v - normal * (2.0f * retroeng::dot(v, normal));
}

Vec3 normalized(const Vec3& v) { return retroeng::normalize(v); }

}  // namespace

void ImpactEffects::draw_blasts(Renderer& renderer,
                                const std::vector<weapons::BlastPose>& blasts,
                                ParticleLevel level,
                                const Vec3& ambient,
                                const EffectTable& effects) {
    if (level == ParticleLevel::Off || blasts.empty()) {
        return;
    }

    const data::EffectRow& fire_row = effects.at(EffectTable::explosion);
    const data::EffectRow& ring_row = effects.at(EffectTable::explosion_dust);
    const data::EffectRow& spark_row = effects.at(EffectTable::explosion_debris);
    const data::EffectRow& smoke_row = effects.at(EffectTable::explosion_smoke);
    const int fire = EffectTable::count(fire_row, level);
    const int ring = EffectTable::count(ring_row, level);
    const int sparks = EffectTable::count(spark_row, level);
    const int smoke = EffectTable::count(smoke_row, level);

    const std::size_t alpha_total =
        blasts.size() * static_cast<std::size_t>(ring + smoke);
    if (blast_alpha_.size() < alpha_total) {
        blast_alpha_.resize(alpha_total);
    }
    const std::size_t add_total =
        blasts.size() * static_cast<std::size_t>(fire + 1 + sparks);
    if (blast_add_.size() < add_total) {
        blast_add_.resize(add_total);
    }

    const Vec3 dust_colour =
        (ambient * 1.8f * Vec3{1.0f, 0.92f, 0.8f} +
         Vec3{0.03f, 0.027f, 0.022f}) *
        EffectTable::tint(ring_row);
    const Vec3 smoke_colour =
        (ambient * 0.22f + Vec3{0.006f, 0.0055f, 0.005f}) *
        EffectTable::tint(smoke_row);
    const Vec3 wind = Atmosphere::outdoor_wind *
                      static_cast<float>(smoke_row.speed);
    const float fireball_span = static_cast<float>(fire_row.life);
    const float ring_span = static_cast<float>(ring_row.life);
    const float spark_span = static_cast<float>(spark_row.life);
    const Vec3 fire_light = EffectTable::light(fire_row);
    const Vec3 spark_light = spark_colour * EffectTable::light(spark_row);
    const float gravity =
        weapons::ImpactPieces::gravity * static_cast<float>(spark_row.gravity);
    std::size_t na = 0;
    std::size_t nb = 0;
    for (const weapons::BlastPose& b : blasts) {
        const float t = b.age;
        const float r = b.radius;
        // Smoke first (under the dust ring and the fire).
        for (int k = 0; k < smoke; ++k) {
            const Vec3 j = Atmosphere::hash3(b.seed * 29 + k, 61);
            const float born = 0.08f + 0.35f * j.x;
            if (t < born) {
                continue;
            }

            const float age = t - born;
            const float u = age / (weapons::BlastCloud::max_life - born);
            const Vec3 start = (j * 2.0f - Vec3::one()) *
                               (r * 0.45f) *
                               static_cast<float>(smoke_row.spread);
            const float rise =
                r * (0.35f + 0.35f * j.y) *
                static_cast<float>(smoke_row.rise);
            const Vec3 at =
                b.at + start +
                Vec3{0.0f, rise * std::sqrt(age) + r * 0.5f, 0.0f} +
                wind * (age * 1.2f);
            const float size =
                r * (0.45f + 0.95f * std::sqrt(u)) * (0.8f + 0.4f * j.z) *
                static_cast<float>(smoke_row.size);
            const float alpha =
                0.55f * std::min(age * 4.0f, 1.0f) *
                std::pow(std::max(1.0f - u, 0.0f), 1.3f) *
                static_cast<float>(smoke_row.intensity);
            Particle& particle = blast_alpha_[na++];
            particle = Particle{};
            particle.position = at;
            particle.size = size;
            particle.colour = Vec4{smoke_colour, alpha};
            particle.spin = j.z * 6.0f + age * 0.3f;
            particle.seed = 3.0f + static_cast<float>(k) +
                            static_cast<float>(b.seed & 31);
        }

        if (t < ring_span) {
            const float spread = 1.0f - std::exp(-t * 4.0f);
            const float fade = std::pow(1.0f - t / ring_span, 2.0f);
            for (int k = 0; k < ring; ++k) {
                const Vec3 j = Atmosphere::hash3(b.seed * 31 + k, 62);
                const float angle =
                    (static_cast<float>(k) + 0.5f * j.x) /
                    static_cast<float>(ring) * tau;
                const Vec3 dir{std::cos(angle), 0.0f, std::sin(angle)};
                const Vec3 at =
                    b.at +
                    dir * (r * (0.25f + 1.05f * spread) *
                           static_cast<float>(ring_row.spread)) +
                    Vec3{0.0f, r * (0.08f + 0.15f * t), 0.0f};
                const float size =
                    r * (0.22f + 0.33f * spread) * (0.8f + 0.4f * j.y) *
                    static_cast<float>(ring_row.size);
                Particle& particle = blast_alpha_[na++];
                particle = Particle{};
                particle.position = at;
                particle.size = size;
                particle.colour = Vec4{
                    dust_colour,
                    0.35f * fade * std::min(t * 20.0f, 1.0f) *
                        static_cast<float>(ring_row.intensity)};
                particle.spin = j.z * 6.0f + t;
                particle.seed = 5.0f + static_cast<float>(k) +
                                static_cast<float>(b.seed & 31);
            }
        }

        if (t < fireball_span) {
            const float u = t / fireball_span;
            const float grow = 1.0f - std::exp(-t * 7.0f);
            const float heat = std::pow(1.0f - u, 1.4f);
            if (t < 0.2f) {
                const float c = 1.0f - t / 0.2f;
                Particle& particle = blast_add_[nb++];
                particle = Particle{};
                particle.position = b.at + Vec3{0.0f, r * 0.3f, 0.0f};
                particle.size = r * (0.8f + 0.8f * grow) *
                                static_cast<float>(fire_row.size);
                particle.colour =
                    Vec4{Vec3{6.0f, 4.6f, 2.6f} * fire_light * c, c};
            }

            for (int k = 0; k < fire; ++k) {
                const Vec3 j = Atmosphere::hash3(b.seed * 37 + k, 63);
                const Vec3 off =
                    (j * 2.0f - Vec3::one()) *
                        (r * 0.4f * grow) *
                        static_cast<float>(fire_row.spread) +
                    Vec3{0.0f,
                         r * (0.35f + 0.4f * u) *
                             static_cast<float>(fire_row.rise),
                         0.0f};
                const float w =
                    r * (0.55f + 0.85f * grow) * (0.7f + 0.4f * j.y) *
                    static_cast<float>(fire_row.size);
                const float bright =
                    2.6f * heat * (k == 0 ? 1.2f : 0.8f);
                Particle& particle = blast_add_[nb++];
                particle = Particle{};
                particle.position = b.at + off;
                particle.size = w;
                particle.colour = Vec4{fire_light * bright, heat};
                particle.spin = t * 2.2f + j.x * 9.0f;
                particle.seed =
                    j.z * 10.0f + static_cast<float>(k) * 1.618f;
                particle.shape = ParticleShape::Flame;
                particle.stretch = 1.05f + 0.3f * j.x;
            }
        }

        if (t < spark_span) {
            const float speed = std::clamp(r / 120.0f, 0.6f, 2.2f);
            for (int k = 0; k < sparks; ++k) {
                const Vec3 j =
                    Atmosphere::hash3(b.seed * 41 + k, 64) * 2.0f -
                    Vec3::one();
                const float life =
                    spark_span * (0.55f + 0.45f * std::fabs(j.z));
                if (t >= life) {
                    continue;
                }

                Vec3 v = normalized(
                             Vec3{j.x, 0.8f + 0.6f * std::fabs(j.y), j.z}) *
                         ((380.0f + 520.0f * std::fabs(j.y)) * speed) *
                         static_cast<float>(spark_row.speed);
                const Vec3 at =
                    b.at + v * t - Vec3{0.0f, 0.5f * gravity * t * t, 0.0f};
                v.y -= gravity * t;
                const float hot = std::pow(1.0f - t / life, 1.3f);
                Particle& particle = blast_add_[nb++];
                particle = Particle{};
                // Every third a darker, bigger bit of debris.
                if (k % 3 == 2) {
                    particle.position = at;
                    particle.size = 2.6f * speed *
                                    static_cast<float>(spark_row.size);
                    particle.colour =
                        Vec4{spark_light * 0.35f, hot};
                    particle.axis = v * 0.02f;
                } else {
                    particle.position = at;
                    particle.size =
                        1.4f * static_cast<float>(spark_row.size);
                    particle.colour = Vec4{spark_light, hot};
                    particle.axis = v * 0.035f;
                }
                particle.shape = ParticleShape::Streak;
            }
        }
    }

    renderer.draw_particles(blast_alpha_.data(), na, ParticleBlend::Alpha,
                            10.0f);
    renderer.draw_particles(blast_add_.data(), nb, ParticleBlend::Add, 12.0f);
}

void ImpactEffects::draw_puffs(Renderer& renderer,
                               const std::vector<weapons::PuffPose>& puffs,
                               ParticleLevel level,
                               const Vec3& ambient,
                               const EffectTable& effects) {
    if (level == ParticleLevel::Off || puffs.empty()) {
        return;
    }

    const data::EffectRow& dust_row = effects.at(EffectTable::impact_dust);
    const data::EffectRow& spark_row = effects.at(EffectTable::impact_sparks);
    const int dust = EffectTable::count(dust_row, level);
    const int sparks = EffectTable::count(spark_row, level);
    const std::size_t dust_total =
        puffs.size() * static_cast<std::size_t>(dust);
    if (dust_.size() < dust_total) {
        dust_.resize(dust_total);
    }
    const std::size_t spark_total =
        puffs.size() * static_cast<std::size_t>(sparks);
    if (sparks_.size() < spark_total) {
        sparks_.resize(spark_total);
    }

    const Vec3 colour =
        (ambient * 1.8f * Vec3{1.0f, 0.92f, 0.8f} +
         Vec3{0.03f, 0.027f, 0.022f}) *
        EffectTable::tint(dust_row);
    const Vec3 spark_light = spark_colour * EffectTable::light(spark_row);
    const float spark_life = static_cast<float>(spark_row.life);
    const float gravity =
        weapons::ImpactPieces::gravity * static_cast<float>(spark_row.gravity);
    std::size_t nd = 0;
    std::size_t ns = 0;
    for (const weapons::PuffPose& p : puffs) {
        const float t = p.age / weapons::BulletPuff::max_life;
        Vec3 bounce = reflect(p.incoming, p.normal);
        for (int k = 0; k < dust; ++k) {
            const Vec3 j = Atmosphere::hash3(p.seed * 13 + k, 51) * 2.0f -
                           Vec3::one();
            const Vec3 way = normalized(p.normal * 1.4f + j * 0.8f);
            // Blown out fast, slowing; then rising a little.
            const float out = (1.0f - std::exp(-p.age * 5.0f)) * 26.0f *
                              p.scale *
                              static_cast<float>(dust_row.speed);
            const Vec3 at =
                p.at + way * out +
                Vec3{0.0f,
                     9.0f * p.age * static_cast<float>(dust_row.rise),
                     0.0f};
            const float size =
                (5.0f + 22.0f * std::sqrt(t)) * p.scale *
                (0.8f + 0.3f * j.z) * static_cast<float>(dust_row.size);
            const float alpha =
                0.42f * std::pow(1.0f - t, 1.6f) *
                std::min(p.age * 30.0f, 1.0f) *
                static_cast<float>(dust_row.intensity);
            Particle& particle = dust_[nd++];
            particle = Particle{};
            particle.position = at;
            particle.size = size;
            particle.colour = Vec4{colour, alpha};
            particle.spin = j.x * 3.0f + t;
            particle.seed = 2.0f + static_cast<float>(k) +
                            static_cast<float>(p.seed & 63);
        }

        if (!p.metal || p.age >= spark_life) {
            continue;
        }

        const float heat = std::pow(1.0f - p.age / spark_life, 1.3f);
        for (int k = 0; k < sparks; ++k) {
            const Vec3 j = Atmosphere::hash3(p.seed * 17 + k, 52) * 2.0f -
                           Vec3::one();
            Vec3 v = normalized(bounce * 0.6f + p.normal * 0.6f + j * 0.7f) *
                     (260.0f + 220.0f * std::fabs(j.y)) *
                     static_cast<float>(spark_row.speed);
            const Vec3 at =
                p.at + v * p.age -
                Vec3{0.0f, 0.5f * gravity * p.age * p.age, 0.0f};
            v.y -= gravity * p.age;
            Particle& particle = sparks_[ns++];
            particle = Particle{};
            particle.position = at;
            particle.size = 1.2f * static_cast<float>(spark_row.size);
            particle.colour = Vec4{spark_light, heat};
            particle.shape = ParticleShape::Streak;
            particle.axis = v * 0.03f;
        }
    }

    renderer.draw_particles(dust_.data(), nd, ParticleBlend::Alpha, 8.0f);
    renderer.draw_particles(sparks_.data(), ns, ParticleBlend::Add, 4.0f);
}

void ImpactEffects::draw_sparks(
    Renderer& renderer,
    const std::vector<weapons::ImpactPieces::Piece>& slots,
    ParticleLevel level, const EffectTable& effects) {
    if (level == ParticleLevel::Off) {
        return;
    }

    const data::EffectRow& row = effects.at(EffectTable::sparks);
    const int extra = EffectTable::count(row, level);
    const std::size_t total =
        slots.size() * static_cast<std::size_t>(1 + extra);
    if (sparks_.size() < total) {
        sparks_.resize(total);
    }

    const Vec3 light = spark_colour * EffectTable::light(row);
    const float time = static_cast<float>(row.life);
    const float size = static_cast<float>(row.size);
    const float scatter = 140.0f * static_cast<float>(row.spread);
    const float gravity =
        weapons::ImpactPieces::gravity * static_cast<float>(row.gravity);
    std::size_t n = 0;
    for (std::size_t i = 0; i < slots.size(); ++i) {
        const weapons::ImpactPieces::Piece& p = slots[i];
        if (!p.active || p.resting || p.age >= time ||
            p.velocity.length_squared() < 1.0f) {
            continue;
        }

        const float heat = std::pow(1.0f - p.age / time, 1.5f);
        Particle& streak = sparks_[n++];
        streak = Particle{};
        streak.position = p.position;
        streak.size = 1.6f * size;
        streak.colour = Vec4{light, heat};
        streak.shape = ParticleShape::Streak;
        streak.axis = p.velocity * 0.06f;
        for (int k = 0; k < extra; ++k) {
            const Vec3 j =
                Atmosphere::hash3(
                    static_cast<int>(i) * 3 + k + p.phase * 7, 41) *
                    2.0f -
                Vec3::one();
            Vec3 v = p.velocity * (0.6f + 0.3f * j.x) + j * scatter;
            const Vec3 at =
                p.position - p.velocity * p.age + v * p.age -
                Vec3{0.0f, 0.5f * gravity * p.age * p.age, 0.0f};
            v.y -= gravity * p.age;
            Particle& particle = sparks_[n++];
            particle = Particle{};
            particle.position = at;
            particle.size = 1.1f * size;
            particle.colour = Vec4{light, heat * 0.8f};
            particle.shape = ParticleShape::Streak;
            particle.axis = v * 0.04f;
        }
    }

    renderer.draw_particles(sparks_.data(), n, ParticleBlend::Add, 4.0f);
}

}  // namespace skynet::enhanced
