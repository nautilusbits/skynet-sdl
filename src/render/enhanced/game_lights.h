#pragma once

// Port of SkyNet.Game/Enhanced/GameLights.cs: the shots' own light in the
// enhanced look, made each frame from the weapons' effects and the bolts in
// flight (the Godot port's ENHANCED muzzle_flash.gd, explosion.gd and
// projectile.gd, removed in git 3dfe3b6). Intensities are at 150 u
// (light_falloff::energy_at_ref); Godot's colours are sRGB, linear here.
//
//   muzzle flash   1.2 -> 0 over its 0.08 s, 600 u, the shot's colour
//   explosion      3.0 -> 0 down its frames (every blast, the robots' deaths
//                  too), max(radius * 5, 600) u, (1, 0.7, 0.4)
//   bullet hit     0.5 -> 0 over 0.08 s, 140 u, the explosion's colour (a
//                  hand laser's hit)
//   bolt in flight 0.5, dark at the muzzle and full 260 u on (it never lights
//                  its shooter), max(splash, 420) u, the bolt's colour
//   laser / plasma by its class and colour (ShotLightTable, a mod's
//                  lights/shots.json), ramped as above, and a short coloured
//                  flash where it strikes (instead of the explosion's warm
//                  light) -- every shooter's: the soldier's, the robots', the
//                  vehicles', a network game's other players and bots
//
// Presentation only: nothing here feeds the simulation.

#include <optional>
#include <vector>

#include "retroeng/core/math.h"
#include "retroeng/render/point_light.h"
#include "retroeng/render/shadow_cascades.h"
#include "gameplay/weapons/weapon_data.h"

namespace skynet::weapons {
class Projectile;
struct Effect;
struct ImpactFlash;
class WeaponSystem;
}  // namespace skynet::weapons

namespace skynet::enhanced {

using retroeng::Vec3;

class ShotLightTable;

/// The game a frame shows: a network game's weapon lights cast no shadows
/// (GitHub #17).
enum class PlayKind { Campaign, Network };

class GameLights {
public:
    /// The soldier's own explosions shadowed at once, the newest (brightest)
    /// first (GitHub #17); they take lamp slots, the soldier's flash its own
    /// (LookLighting).
    static constexpr int shadowed_blasts = 1;

    static constexpr float flash_intensity = 1.2f;
    static constexpr float flash_range = 600.0f;
    static constexpr float explosion_intensity = 3.0f;
    static constexpr float explosion_range_scale = 5.0f;
    static constexpr float explosion_range_min = 600.0f;
    /// A bullet's hit: a hand laser's (it lit like a grenade, an uzi's burst
    /// flooded rooms).
    static constexpr float hit_intensity = 0.5f;
    static constexpr float hit_range = 140.0f;
    static constexpr float hit_life = 0.08f;
    /// projectile.gd LIGHT_ENERGY and LIGHT_RAMP.
    static constexpr float bolt_intensity = 0.5f;
    static constexpr float bolt_ramp = 260.0f;
    static constexpr float bolt_range_min = 420.0f;

    /// explosion.gd's light colour (sRGB).
    static Vec3 explosion_srgb();
    /// fly_camera.gd _KIND_COLOR / enemy.gd _ammo_color / projectile.gd (sRGB).
    static Vec3 bullet_srgb();
    static Vec3 laser_srgb();
    static Vec3 plasma_srgb();
    static Vec3 rocket_srgb();
    static Vec3 robot_bolt_srgb();

    /// The same colours in linear light.
    static const Vec3& explosion();
    static const Vec3& bullet();
    static const Vec3& laser();
    static const Vec3& plasma();
    static const Vec3& rocket();
    static const Vec3& robot_bolt();

    /// A shot's light colour (linear) by its ammo: a hitscan shot warm white; a
    /// bolt by its model (LASER1 red, LASER2 blue, ROCKET orange), else the
    /// soldier's default orange or the robots' red-orange.
    static Vec3 colour_of(const weapons::AmmoRecord* ammo, bool robot = false);

    /// A muzzle flash's light: 1.2 fading to 0 over its life.
    static retroeng::render::PointLight flash_light(
        const weapons::Effect& effect);

    /// An explosion's light: 3.0 stepping down its frames, (1 - frame / frames).
    static retroeng::render::PointLight explosion_light(
        const weapons::Effect& effect);

    /// A bullet's hit: hit_intensity fading to 0 over hit_life.
    static retroeng::render::PointLight hit_light(
        const weapons::Effect& effect);

    /// A bolt's light (null for a lobbed body or a hitscan record), ramped over
    /// the first bolt_ramp units of its flight: a laser's (and any bolt a mod
    /// names) from `table` (null: current()), else 0.5 over max(splash, 420) u.
    static std::optional<retroeng::render::PointLight> bolt_light(
        const weapons::Projectile& projectile,
        const ShotLightTable* table = nullptr);

    /// A bolt's impact flash: its table light fading linearly over its life
    /// (null: none).
    static std::optional<retroeng::render::PointLight> impact_light(
        const weapons::ImpactFlash& flash,
        const ShotLightTable* table = nullptr);

    /// Adds the weapons' lights that shine now to `into`. A shot whose table
    /// light has an impact flash lights its impact with that, not the
    /// explosion's. Shadows at `shadows` High only (GitHub #5: a phone's Low
    /// can't spare the ~3 ms) and in a PlayKind::Campaign only (GitHub #17):
    /// the soldier's own muzzle flash and the newest shadowed_blasts of his
    /// explosions; others' flashes, impacts, bolts and blasts (a robot's, a
    /// death's) light shadowless.
    static void append(
        std::vector<retroeng::render::PointLight>& into,
        const weapons::WeaponSystem& weapons,
        const ShotLightTable* table = nullptr,
        retroeng::render::ShadowQuality shadows =
            retroeng::render::ShadowQuality::Off,
        PlayKind play = PlayKind::Campaign);

private:
    /// An effect's light: an explosion's, a bullet hit's or a muzzle flash's
    /// (zero energy: none, or its shot's table impact flash lights it
    /// instead).
    static retroeng::render::PointLight effect_light(
        const weapons::Effect& effect, const ShotLightTable& table);
};

}  // namespace skynet::enhanced
