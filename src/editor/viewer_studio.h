#pragma once

// Port of SkyNet.Edit/ViewerStudio.cs: the asset viewers' own scene (a
// TargetScene per view target): the subject at the origin, lit by a neutral
// studio light in the enhanced look (a key light and a soft ambient, no haze,
// stars or clouds: the backdrop is the clear colour), unlit in the original
// look. The window's shadow quality is kept (another one rebuilds the shared
// shadow map).
//
//   frame lighting none ─► scene(): the palette look
//   frame lighting      ─► key (upper left, camera side) + sky/ground fill,
//                          the frame's shadows, glow, relief
//   effect lights       ─► fire: a warm lamp over its foot; explosion: a flash
//                          fading with its age

#include <optional>
#include <string_view>
#include <vector>

#include "retroeng/core/math.h"
#include "retroeng/render/frame_packet.h"
#include "retroeng/render/lighting.h"
#include "retroeng/render/point_light.h"

namespace skynet::editor {

class ViewerStudio {
public:
    /// Where a viewer's subject stands.
    static const retroeng::Vec3& subject();

    /// The viewer's scene: unlit without `frame` (the original look), else the
    /// studio light with the frame's shadow quality, its shadows reaching
    /// `reach` (the camera's far end).
    static retroeng::render::TargetScene scene(
        const std::optional<retroeng::render::Lighting>& frame, float reach,
        std::vector<retroeng::render::PointLight> lights = {});

    /// The point lights an effect previewed at subject() casts (none for
    /// most): a fire's lamp as the game's, an explosion's flash fading over
    /// the preview's run.
    static std::vector<retroeng::render::PointLight> effect_lights(
        std::string_view effect, float scale, float age);
};

}  // namespace skynet::editor
