#pragma once

// Port of SkyNet.App/AppHost.Scope.cs: the laser rifle's live scope (issue
// #12, LaserScope): the frame's scene again as an inset over the gun's
// monitor, magnified around the crosshair and mapped to the green ramp.
//
//   main view --> x (2 * frame / scope) about the crosshair (the projection's
//                 centre, above the panel)
//             --> inset over the canvas at the gun's corner + LaserScope::area
//             --> ViewRemap: original table (index -> green), enhanced ramp
//                 (brightness -> green)

#include "retroeng/core/math.h"
#include "retroeng/render/handles.h"

#include "render/weapons/laser_scope.h"

namespace retroeng::render {
class Renderer;
}
namespace skynet::formats {
class GameData;
}
namespace skynet::weapons {
class ViewModel;
}

namespace skynet::app {

struct FrameSnapshot;

class ScopeInset {
public:
    /// The data set goes: the tables are made again from the next.
    void drop_data() { remap_data_ = nullptr; }

    /// Over the DOS gun art of `gun_model`; `cover`: what hides the live
    /// scene.
    void draw(retroeng::render::Renderer& renderer,
              const formats::GameData& data, weapons::ViewModel& gun_model,
              const FrameSnapshot& s, weapons::ScopeCover cover);

private:
    /// The green table and ramp, again when a level's scope freed them or the
    /// data changed; false without a palette.
    bool make_remap(retroeng::render::Renderer& renderer,
                    const formats::GameData& data);

    /// The green table (original look) and ramp (enhanced), made on first use
    /// for the data they came from.
    retroeng::render::TextureHandle table_;
    retroeng::render::TextureHandle ramp_;
    const formats::GameData* remap_data_ = nullptr;
    /// The cleared sky's green: under the inset, where the scene draws none.
    retroeng::Vec4 sky_;
};

}  // namespace skynet::app
