#include "app/present_mode.h"

#include <algorithm>

namespace skynet::app {

using retroeng::render::Latency;
using retroeng::render::VSync;

std::vector<VSync> probe_vsync(retroeng::render::Renderer& renderer) {
    // OFF falls back to ADAPTIVE, then ON: one try tells both when OFF fails.
    std::vector<VSync> supported{VSync::On};
    renderer.set_vsync(VSync::Off);
    const VSync off = renderer.vsync();
    if (off != VSync::On) {
        supported.push_back(off);
    }
    if (off == VSync::Off) {
        renderer.set_vsync(VSync::Adaptive);
        if (renderer.vsync() == VSync::Adaptive) {
            supported.push_back(VSync::Adaptive);
        }
    }
    renderer.set_vsync(VSync::On);
    return supported;
}

VSync vsync_in_effect(VSync wanted, const std::vector<VSync>& supported) {
    return retroeng::render::present_modes::choose(wanted, [&](VSync m) {
        return std::find(supported.begin(), supported.end(), m) !=
               supported.end();
    });
}

void set_vsync(retroeng::render::Renderer& renderer, VSync mode,
               const std::vector<VSync>& supported) {
    const VSync used = vsync_in_effect(mode, supported);
    renderer.set_vsync(used);
    renderer.set_latency(used == VSync::On ? Latency::Smooth : Latency::Low);
}

}  // namespace skynet::app
