#pragma once

// Port of SkyNet.Game/Enhanced/EnhancedEffects.cs: the enhanced look's effects
// as the game and the editor show them, one code for both: ENHANCED OPTIONS put
// on the level and the weapons' view (apply()), and each frame's point lights
// (gather(): the level's map lights with the lamp posts, its art lamps and
// fires, live from its behaviour, and the weapons' flashes, blasts and bolts).
// The flames, embers, smoke columns and dust draw with the level, impact dust
// and explosions with the weapons' view. Nothing here runs in the original
// look.
//
// The C# Apply(Level, MenuSettings, ...) waits for MenuSettings: this port
// takes the light budget and the particle level directly.

#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

#include "retroeng/core/math.h"
#include "retroeng/render/point_light.h"

#include "render/enhanced/game_lights.h"
#include "render/enhanced/lamp_shadows.h"
#include "world/lights/level_lights.h"
#include "render/enhanced/light_gather.h"
#include "core/options.h"

namespace retroeng::render {
class Renderer;
}

namespace skynet::formats {
class GameData;
}

namespace skynet {
class Level;
}

namespace skynet::behaviour {
class LevelBehaviour;
}

namespace skynet::weapons {
class WeaponRenderer;
class WeaponSystem;
}

namespace skynet::enhanced {

using retroeng::Vec3;

class EnhancedEffects {
public:
    EnhancedEffects();
    ~EnhancedEffects();

    EnhancedEffects(const EnhancedEffects&) = delete;
    EnhancedEffects& operator=(const EnhancedEffects&) = delete;

    /// The shown level's lights (null until the first gather() in the enhanced
    /// look).
    const lights::LevelLights* lights() const {
        return lights_ ? &*lights_ : nullptr;
    }

    /// ENHANCED OPTIONS' light budget and particles on `level` and the
    /// weapons' view; with `effects` off (the editor's View > Effects) no
    /// flames, smoke, embers or dust. Called before Level::apply().
    static void apply(Level& level, int light_budget, ParticleLevel particles,
                      weapons::WeaponRenderer* weapons = nullptr,
                      bool effects = true);

    /// Sets the renderer's lights for a frame seen from `eye` at `seconds`:
    /// none in the original look (no renderer lighting) or with no level.
    /// `behaviour` switches the map's lights (null: as placed), `weapons` adds
    /// its lights, `lamp_posts` off leaves out the lamp posts' pools
    /// (MastLamps).
    void gather(retroeng::render::Renderer& renderer, Level* level,
                const formats::GameData& data, const Vec3& eye,
                float seconds, behaviour::LevelBehaviour* behaviour = nullptr,
                weapons::WeaponSystem* weapons = nullptr,
                bool lamp_posts = true);

    /// Sets the renderer's lights from `lights` (collect(), on the
    /// simulation's thread): the most important for `eye` within `reach`, up to
    /// `budget`.
    void apply(retroeng::render::Renderer& renderer,
               const std::vector<retroeng::render::PointLight>& lights,
               const Vec3& eye, float reach, int budget);

    /// Adds the frame's candidate lights to `into`: the level's map lights
    /// (switched by `behaviour`), art lamps and fires, and the weapons' lights
    /// (shadowed at `shadows` High: the frame's Lighting::shadow_quality, no
    /// default, so a caller can't leave them unshadowed by omission, GitHub
    /// #17; none in a `play` network game). The lamps that matter most to
    /// `eye` take the shadowed slots the weapons leave (LampShadows).
    void collect(std::vector<retroeng::render::PointLight>& into,
                 Level& level, const formats::GameData& data, float seconds,
                 const Vec3& eye, retroeng::render::ShadowQuality shadows,
                 PlayKind play,
                 behaviour::LevelBehaviour* behaviour = nullptr,
                 weapons::WeaponSystem* weapons = nullptr,
                 bool lamp_posts = true);

    /// Forgets the level's lights (its level is gone; the next gather() builds
    /// them).
    void forget();

    /// The level a light cache was built for: its address and its load
    /// (Level::load_id). A map loaded after another may take the old one's
    /// freed address (MAP.010 -> MAP.011 kept MAP.010's lights).
    struct LevelKey {
        const Level* at = nullptr;
        std::uint64_t load = 0;
    };

    /// Whether lights built for `built` still serve `shown`.
    static bool same_level(const LevelKey& built, const LevelKey& shown);

private:
    std::unique_ptr<lights::LevelLights> lights_;
    LevelKey lights_of_;
    bool lights_with_posts_ = false;
    std::unique_ptr<lights::BehaviourLights> states_;
    const behaviour::LevelBehaviour* states_of_ = nullptr;
    LightGather gather_;
    LampShadows lamp_shadows_;
};

}  // namespace skynet::enhanced
