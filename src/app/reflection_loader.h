#pragma once

// Port of SkyNet.App/AppHost.Reflections.cs: the ENHANCED look's reflection
// probes at a map's load: read from the user folder's cache, else captured
// (one frame a probe: the static level and its lamps, seen from the probe all
// around) and saved.
//
//   enter_level -> load -> cache hit ---------------------------> set_reflection_probes -> lighting
//                       \ miss -> ReflectionPlacement -> probe_frame x n -> save -/

#include <optional>
#include <string>
#include <vector>

#include "retroeng/render/point_light.h"
#include "retroeng/render/renderer.h"

#include "render/enhanced/enhanced_effects.h"
#include "render/level.h"

namespace skynet::behaviour {
class LevelBehaviour;
}
namespace skynet::formats {
class GameData;
}
namespace skynet::settings {
struct MenuSettings;
}
namespace skynet::weapons {
class WeaponSystem;
}

namespace skynet::app {

class DataPrint;
class LoadingScreen;

/// What a map's probes are captured with.
struct ProbeScene {
    retroeng::render::Renderer& renderer;
    enhanced::EnhancedEffects& effects;
    const formats::GameData& data;
    const settings::MenuSettings& settings;
    /// The mods' mounted files (they key the cache).
    const std::vector<std::string>& mods;
    enhanced::PlayKind play;
    behaviour::LevelBehaviour* behaviour = nullptr;
    weapons::WeaponSystem* weapons = nullptr;
};

class ReflectionLoader {
public:
    ReflectionLoader(DataPrint& print, LoadingScreen& loading)
        : print_(print), loading_(loading) {}

    /// The map's probes in the ENHANCED look (none in the original), the
    /// renderer's lighting made again with them: its shadows, nullopt when it
    /// stayed as it was.
    std::optional<retroeng::render::ShadowQuality> load(
        Level& map, const ProbeScene& scene);

private:
    /// The map's probe file in the cache; nullopt without a fingerprint.
    std::optional<std::string> file_of(int map, const ProbeScene& scene);
    /// The map's probes captured, one frame each; nullopt when it has no floor
    /// or a capture did not come back.
    std::optional<retroeng::render::Reflections::Probes> capture(
        Level& map, const ProbeScene& scene);
    /// One lit frame of the static level and its lamps around `place`, the
    /// capture asked for it.
    void probe_frame(Level& map, const ProbeScene& scene,
                     const retroeng::render::ProbeCapture& place,
                     retroeng::render::ProbeDone done);

    DataPrint& print_;
    LoadingScreen& loading_;
    /// The capture frame's level state and lamps.
    LevelFrame frame_;
    std::vector<retroeng::render::PointLight> lights_;
};

}  // namespace skynet::app
