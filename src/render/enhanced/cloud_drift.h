#pragma once

// Port of SkyNet.Game/Enhanced/CloudDrift.cs: the map's own cloud deck
// (StarrySky, SunsetSky) drifting slowly over the map on the effects' clock.

#include "retroeng/core/math.h"

namespace retroeng::render {
class Renderer;
}

namespace skynet::enhanced {

class CloudDrift {
public:
    /// The world's scale: the decks' heights and sizes are set in metres.
    static constexpr float units_per_metre = 40.0f;

    /// Moves the deck of the renderer's light on; nothing without one.
    static void apply(retroeng::render::Renderer& renderer);

private:
    /// The drift (units a second: about 3 m/s).
    static constexpr retroeng::Vec3 speed{72.0f, 0.0f, 96.0f};
};

}  // namespace skynet::enhanced
