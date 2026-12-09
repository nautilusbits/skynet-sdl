// Port of SkyNet.Game/Menu/EnhancedScreen.cs's EnhancedOptions.

#include "ui/menu/enhanced_options.h"

#include <algorithm>
#include <array>

#include "settings/menu_settings.h"

namespace skynet::menu {

namespace {

constexpr std::array<settings::ShadowQuality, 3> shadow_order{
    settings::ShadowQuality::Off, settings::ShadowQuality::Low, settings::ShadowQuality::High};
constexpr std::array<settings::AntiAliasing, 4> aa_order{
    settings::AntiAliasing::Off, settings::AntiAliasing::Fxaa, settings::AntiAliasing::Msaa2,
    settings::AntiAliasing::Msaa4};
constexpr std::array<ReliefLevel, 4> relief_order{
    ReliefLevel::Off, ReliefLevel::Low, ReliefLevel::Medium, ReliefLevel::High};
constexpr std::array<ParticleLevel, 3> particle_order{
    ParticleLevel::Off, ParticleLevel::Low, ParticleLevel::High};
constexpr std::array<settings::TextureFiltering, 7> filter_order{
    settings::TextureFiltering::Nearest,      settings::TextureFiltering::Bilinear,
    settings::TextureFiltering::Trilinear,    settings::TextureFiltering::Anisotropic2,
    settings::TextureFiltering::Anisotropic4, settings::TextureFiltering::Anisotropic8,
    settings::TextureFiltering::Anisotropic16};
constexpr std::array<int, 2> budgets{settings::MenuSettings::low_light_budget,
                                     settings::MenuSettings::high_light_budget};

/// The next of `order` after `value`, wrapping; a value not in it starts from
/// the first.
template <typename T, std::size_t N>
T step_in(const std::array<T, N>& order, T value, int by) {
    auto at = std::find(order.begin(), order.end(), value);
    if (at == order.end()) {
        return order[0];
    }

    const auto i = static_cast<int>(at - order.begin());
    const auto n = static_cast<int>(order.size());
    return order[static_cast<std::size_t>(((i + by) % n + n) % n)];
}

}  // namespace

settings::TextureFiltering EnhancedOptions::step_filter(settings::TextureFiltering f, int by) {
    return step_in(filter_order, f, by);
}

std::string EnhancedOptions::name(settings::TextureFiltering f) {
    switch (f) {
        case settings::TextureFiltering::Nearest:
            return "NEAREST";
        case settings::TextureFiltering::Bilinear:
            return "BILINEAR";
        case settings::TextureFiltering::Trilinear:
            return "TRILINEAR";
        case settings::TextureFiltering::Anisotropic2:
            return "ANISOTROPIC 2X";
        case settings::TextureFiltering::Anisotropic4:
            return "ANISOTROPIC 4X";
        case settings::TextureFiltering::Anisotropic8:
            return "ANISOTROPIC 8X";
        default:
            return "ANISOTROPIC 16X";
    }
}

ParticleLevel EnhancedOptions::step_particles(ParticleLevel p, int by) {
    return step_in(particle_order, p, by);
}

std::string EnhancedOptions::name(ParticleLevel p) {
    switch (p) {
        case ParticleLevel::Low:
            return "LOW";
        case ParticleLevel::High:
            return "HIGH";
        default:
            return "OFF";
    }
}

settings::ShadowQuality EnhancedOptions::step_shadows(settings::ShadowQuality q, int by) {
    return step_in(shadow_order, q, by);
}

std::string EnhancedOptions::name(settings::ShadowQuality q) {
    switch (q) {
        case settings::ShadowQuality::Low:
            return "LOW";
        case settings::ShadowQuality::High:
            return "HIGH";
        default:
            return "OFF";
    }
}

ReliefLevel EnhancedOptions::step_relief(ReliefLevel r, int by) {
    return step_in(relief_order, r, by);
}

std::string EnhancedOptions::name(ReliefLevel r) {
    switch (r) {
        case ReliefLevel::Low:
            return "LOW";
        case ReliefLevel::Medium:
            return "MEDIUM";
        case ReliefLevel::High:
            return "HIGH";
        default:
            return "OFF";
    }
}

settings::AntiAliasing EnhancedOptions::step_anti_aliasing(settings::AntiAliasing a, int by) {
    return step_in(aa_order, a, by);
}

std::string EnhancedOptions::name(settings::AntiAliasing a) {
    switch (a) {
        case settings::AntiAliasing::Fxaa:
            return "FXAA";
        case settings::AntiAliasing::Msaa2:
            return "MSAA 2X";
        case settings::AntiAliasing::Msaa4:
            return "MSAA 4X";
        default:
            return "OFF";
    }
}

int EnhancedOptions::step_light_budget(int budget, int by) {
    return step_in(budgets, budget, by);
}

std::string EnhancedOptions::lights_name(int budget) {
    if (budget <= settings::MenuSettings::low_light_budget) {
        return "LOW (" + std::to_string(settings::MenuSettings::low_light_budget) + ")";
    }
    return "HIGH (" + std::to_string(settings::MenuSettings::high_light_budget) + ")";
}

int EnhancedOptions::step_ambient(int ambient, int by) {
    return std::clamp(ambient + by * settings::MenuSettings::ambient_step,
                      settings::MenuSettings::min_ambient, settings::MenuSettings::max_ambient);
}

}  // namespace skynet::menu
