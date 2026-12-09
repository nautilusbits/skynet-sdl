#pragma once

// Port of SkyNet.Game/Menu/EnhancedScreen.cs's EnhancedOptions: the ENHANCED
// OPTIONS screen's steps and names, without SDL or the GPU.

#include <string>

#include "settings/menu_settings.h"
#include "core/options.h"

namespace skynet::menu {

class EnhancedOptions {
public:
    static ParticleLevel step_particles(ParticleLevel p, int step);
    static std::string name(ParticleLevel p);

    static settings::ShadowQuality step_shadows(settings::ShadowQuality q, int step);
    static std::string name(settings::ShadowQuality q);

    static ReliefLevel step_relief(ReliefLevel r, int step);
    static std::string name(ReliefLevel r);

    static settings::AntiAliasing step_anti_aliasing(settings::AntiAliasing a, int step);
    static std::string name(settings::AntiAliasing a);

    static int step_light_budget(int budget, int step);
    /// "LOW (64)" / "HIGH (256)".
    static std::string lights_name(int budget);

    static int step_ambient(int ambient, int step);
    static settings::TextureFiltering step_filter(settings::TextureFiltering f, int step);
    static std::string name(settings::TextureFiltering f);
};

}  // namespace skynet::menu
