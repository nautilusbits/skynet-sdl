#include "render/enhanced/cloud_drift.h"

#include "retroeng/render/renderer.h"

namespace skynet::enhanced {

void CloudDrift::apply(retroeng::render::Renderer& renderer) {
    if (!renderer.lighting() || !renderer.lighting()->clouds) {
        return;
    }

    retroeng::render::Lighting lit = *renderer.lighting();
    lit.clouds->drift = speed * renderer.effect_time();
    renderer.set_lighting(lit);
}

}  // namespace skynet::enhanced
