#include "render/enhanced/game_lights.h"

#include <algorithm>
#include <cmath>

#include "retroeng/render/lights.h"
#include "world/lights/level_lights.h"
#include "render/enhanced/shot_lights.h"
#include "gameplay/weapons/damage.h"
#include "gameplay/weapons/projectile.h"
#include "gameplay/weapons/weapon_system.h"

namespace skynet::enhanced {

using retroeng::render::PointLight;
using retroeng::render::ShadowQuality;
using retroeng::render::light_falloff::energy_at_ref;
using weapons::AmmoFamily;
using weapons::AmmoRecord;
using weapons::Effect;
using weapons::ImpactFlash;
using weapons::Projectile;

namespace {

/// Whether `text` starts with `prefix`, ignoring case (C#'s OrdinalIgnoreCase).
bool starts_with_ignore_case(std::string_view text, std::string_view prefix) {
    if (prefix.size() > text.size()) {
        return false;
    }
    for (std::size_t i = 0; i < prefix.size(); ++i) {
        const auto a = static_cast<unsigned char>(text[i]);
        const auto b = static_cast<unsigned char>(prefix[i]);
        const auto folded = [](unsigned char c) {
            return c >= 'A' && c <= 'Z' ? static_cast<unsigned char>(c - 'A' + 'a')
                                        : c;
        };
        if (folded(a) != folded(b)) {
            return false;
        }
    }
    return true;
}

}  // namespace

Vec3 GameLights::explosion_srgb() { return Vec3{1.0f, 0.7f, 0.4f}; }
Vec3 GameLights::bullet_srgb() { return Vec3{1.0f, 0.92f, 0.55f}; }
Vec3 GameLights::laser_srgb() { return Vec3{1.0f, 0.32f, 0.22f}; }
Vec3 GameLights::plasma_srgb() { return Vec3{0.45f, 0.7f, 1.0f}; }
Vec3 GameLights::rocket_srgb() { return Vec3{1.0f, 0.75f, 0.4f}; }
Vec3 GameLights::robot_bolt_srgb() { return Vec3{1.0f, 0.45f, 0.22f}; }

const Vec3& GameLights::explosion() {
    static const Vec3 value = lights::LevelLights::linear(explosion_srgb());
    return value;
}

const Vec3& GameLights::bullet() {
    static const Vec3 value = lights::LevelLights::linear(bullet_srgb());
    return value;
}

const Vec3& GameLights::laser() {
    static const Vec3 value = lights::LevelLights::linear(laser_srgb());
    return value;
}

const Vec3& GameLights::plasma() {
    static const Vec3 value = lights::LevelLights::linear(plasma_srgb());
    return value;
}

const Vec3& GameLights::rocket() {
    static const Vec3 value = lights::LevelLights::linear(rocket_srgb());
    return value;
}

const Vec3& GameLights::robot_bolt() {
    static const Vec3 value = lights::LevelLights::linear(robot_bolt_srgb());
    return value;
}

Vec3 GameLights::colour_of(const AmmoRecord* ammo, bool robot) {
    if (ammo == nullptr || ammo->family == AmmoFamily::Hitscan) {
        return bullet();
    }

    if (starts_with_ignore_case(ammo->model, "LASER1")) {
        return laser();
    }
    if (starts_with_ignore_case(ammo->model, "LASER2")) {
        return plasma();
    }
    if (starts_with_ignore_case(ammo->model, "ROCKET")) {
        return rocket();
    }
    return robot ? robot_bolt()
                 : ammo->family == AmmoFamily::Bolt ? rocket() : bullet();
}

PointLight GameLights::flash_light(const Effect& effect) {
    return PointLight{
        effect.position, colour_of(effect.ammo), flash_range,
        energy_at_ref(flash_intensity *
                      std::max(0.0f, 1.0f - effect.age /
                                              std::max(effect.life, 1e-4f)))};
}

PointLight GameLights::explosion_light(const Effect& effect) {
    const float frames =
        std::max(1.0f, std::nearbyint(effect.life * Effect::fps));
    const float k =
        std::max(0.0f, 1.0f - static_cast<float>(effect.frame()) / frames);
    return PointLight{
        effect.position, explosion(),
        std::max(effect.size * 0.5f * explosion_range_scale,
                 explosion_range_min),
        energy_at_ref(explosion_intensity * k)};
}

std::optional<PointLight> GameLights::bolt_light(
    const Projectile& projectile, const ShotLightTable* table) {
    if (projectile.done || projectile.lobbed() ||
        projectile.ammo().family != AmmoFamily::Bolt) {
        return std::nullopt;
    }

    const ShotLightTable& shots = table != nullptr ? *table
                                                   : ShotLightTable::current();
    const bool robot = projectile.source != nullptr;
    const float travelled = projectile.age * projectile.velocity.length();
    const float ramp = std::clamp(travelled / bolt_ramp, 0.0f, 1.0f);
    if (const std::optional<ShotLight> shot =
            shots.for_ammo(projectile.ammo(), robot)) {
        return PointLight{projectile.position, shot->colour, shot->range,
                          shot->energy * ramp};
    }

    const float range =
        std::max(projectile.ammo().blasts()
                     ? Blast::radius(projectile.ammo().strength())
                     : 0.0f,
                 bolt_range_min);
    return PointLight{projectile.position,
                      colour_of(&projectile.ammo(), robot), range,
                      energy_at_ref(bolt_intensity * ramp)};
}

std::optional<PointLight> GameLights::impact_light(
    const ImpactFlash& flash, const ShotLightTable* table) {
    if (flash.ammo == nullptr) {
        return std::nullopt;
    }

    const ShotLightTable& shots = table != nullptr ? *table
                                                   : ShotLightTable::current();
    const std::optional<ShotLight> shot = shots.for_ammo(*flash.ammo,
                                                         flash.robot);
    if (!shot || !(shot->impact_life > 0.0f) ||
        flash.age >= shot->impact_life) {
        return std::nullopt;
    }

    return PointLight{flash.at, shot->colour, shot->impact_range,
                      shot->impact_energy * (1.0f - flash.age /
                                                         shot->impact_life)};
}

PointLight GameLights::hit_light(const Effect& effect) {
    return PointLight{
        effect.position, explosion(), hit_range,
        energy_at_ref(hit_intensity *
                      std::max(0.0f, 1.0f - effect.age / hit_life))};
}

PointLight GameLights::effect_light(const Effect& effect,
                                    const ShotLightTable& table) {
    if (effect.done()) {
        return PointLight{};
    }
    if (effect.animated && effect.ammo != nullptr) {
        const std::optional<ShotLight> shot = table.for_ammo(*effect.ammo);
        if (shot && shot->impact_life > 0.0f) {
            return PointLight{};
        }
    }

    if (effect.animated && effect.kind == weapons::EffectKind::Impact) {
        return hit_light(effect);
    }
    if (effect.animated) {
        return explosion_light(effect);
    }
    return effect.bank == weapons::WeaponSystem::flash_bank
               ? flash_light(effect)
               : PointLight{};
}

void GameLights::append(std::vector<PointLight>& into,
                        const weapons::WeaponSystem& weapons,
                        const ShotLightTable* table, ShadowQuality shadows,
                        PlayKind play) {
    const ShotLightTable& shots = table != nullptr ? *table
                                                   : ShotLightTable::current();
    const bool casts =
        shadows == ShadowQuality::High && play == PlayKind::Campaign;

    // Only the soldier's own blasts shadow (a robot's held a lamp's slot a
    // second and made its still map redrawn); those before the newest
    // shadowed_blasts light shadowless.
    const auto own_blast = [](const Effect& effect) {
        return effect.kind == weapons::EffectKind::Explosion &&
               effect.owner == weapons::EffectOwner::Soldier;
    };
    int blasts = 0;
    for (const Effect& effect : weapons.effects()) {
        if (own_blast(effect) && effect_light(effect, shots).energy > 0.0f) {
            ++blasts;
        }
    }

    int unshadowed = blasts - shadowed_blasts;
    for (const Effect& effect : weapons.effects()) {
        PointLight light = effect_light(effect, shots);
        if (light.energy <= 0.0f) {
            continue;
        }

        const bool shadowed =
            effect.kind == weapons::EffectKind::OwnFlash ||
            (own_blast(effect) && unshadowed-- <= 0);
        // The own flash shadows full each shot in the engine's flash slot
        // (GitHub #61); a blast lives its frames, so it fades in and out like
        // a lamp.
        light.casts_shadow = casts && shadowed;
        light.shadow_role = effect.kind == weapons::EffectKind::OwnFlash
                                ? retroeng::render::ShadowRole::Flash
                                : retroeng::render::ShadowRole::Lamp;
        into.push_back(light);
    }

    for (const Projectile& projectile : weapons.projectiles()) {
        if (const std::optional<PointLight> light =
                bolt_light(projectile, &shots);
            light && light->energy > 0.0f) {
            into.push_back(*light);
        }
    }

    for (const ImpactFlash& flash : weapons.impacts()) {
        if (const std::optional<PointLight> light = impact_light(flash, &shots);
            light && light->energy > 0.0f) {
            into.push_back(*light);
        }
    }
}

}  // namespace skynet::enhanced
