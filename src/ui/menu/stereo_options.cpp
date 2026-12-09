// Port of SkyNet.Game/Menu/StereoScreen.cs's StereoOptions.

#include "ui/menu/stereo_options.h"

#include <algorithm>
#include <cstdlib>
#include <iomanip>
#include <sstream>

#include "settings/menu_settings.h"

namespace skynet::menu {

namespace {

/// The value nearest `value` in `order` (a depth set elsewhere).
template <std::size_t N>
int nearest(const std::array<int, N>& order, int value) {
    return *std::min_element(order.begin(), order.end(),
                             [value](int a, int b) {
                                 return std::abs(a - value) <
                                        std::abs(b - value);
                             });
}

/// The value after `step` steps through `order`, wrapping; an unknown value
/// starts from the first.
template <typename T, std::size_t N>
T step_through(const std::array<T, N>& order, const T& value, int step) {
    auto at = std::find(order.begin(), order.end(), value);
    if (at == order.end()) {
        return order[0];
    }

    const auto i = static_cast<int>(at - order.begin());
    const auto n = static_cast<int>(order.size());
    return order[static_cast<std::size_t>(
        ((i + step) % n + n) % n)];
}

template <std::size_t N>
std::string step_through(const std::array<std::string_view, N>& order,
                         std::string_view value, int step) {
    auto at = std::find(order.begin(), order.end(), value);
    if (at == order.end()) {
        return std::string(order[0]);
    }

    const auto i = static_cast<int>(at - order.begin());
    const auto n = static_cast<int>(order.size());
    return std::string(order[static_cast<std::size_t>(
        ((i + step) % n + n) % n)]);
}

}  // namespace

const std::array<std::string_view, 5>& StereoOptions::viewers() {
    static const std::array<std::string_view, 5> names{
        "generic", "cardboard1", "cardboard2", "flat", "custom"};
    return names;
}

std::string StereoOptions::step_mode(std::string_view mode, int step) {
    std::string current = "off";
    if (std::optional<retroeng::render::StereoOutput> parsed =
            retroeng::render::StereoOutput::parse(mode)) {
        current = parsed->name();
    }

    return step_through(retroeng::render::StereoOutput::names(), current, step);
}

int StereoOptions::step_separation(int separation, int step) {
    return std::clamp(separation + step, 0, settings::MenuSettings::max_stereo_separation);
}

int StereoOptions::step_depth(int depth, int step) {
    return step_through(depths, nearest(depths, depth), step);
}

int StereoOptions::step_canvas_depth(int depth, int step) {
    return step_through(canvas_depths, nearest(canvas_depths, depth), step);
}

int StereoOptions::step_hud_size(int size, int step) {
    return step_through(hud_sizes, nearest(hud_sizes, size), step);
}

int StereoOptions::step_hud_lift(int lift, int step) {
    return step_through(hud_lifts, nearest(hud_lifts, lift), step);
}

std::string StereoOptions::step_viewer(std::string_view viewer, int step) {
    return step_through(viewers(), viewer, step);
}

retroeng::platform::HeadTracking StereoOptions::step_head(
    retroeng::platform::HeadTracking head, int step) {
    using retroeng::platform::HeadTracking;
    static const std::array<settings::HeadTracking, 2> order{settings::HeadTracking::Off,
                                                   settings::HeadTracking::Gyro};
    return step_through(order, head, step);
}

retroeng::platform::AimCoupling StereoOptions::step_aim(
    retroeng::platform::AimCoupling aim, int step) {
    using retroeng::platform::AimCoupling;
    static const std::array<settings::AimCoupling, 2> order{settings::AimCoupling::Coupled,
                                                  settings::AimCoupling::Decoupled};
    return step_through(order, aim, step);
}

std::string StereoOptions::mode_name(std::string_view mode) {
    std::string name = "off";
    if (std::optional<retroeng::render::StereoOutput> parsed =
            retroeng::render::StereoOutput::parse(mode)) {
        name = parsed->name();
    }

    if (name == "sbs") {
        return "SIDE BY SIDE";
    }
    if (name == "sbsr") {
        return "SBS SWAPPED";
    }
    if (name == "sbsfull") {
        return "SBS FULL";
    }
    if (name == "crossview") {
        return "CROSS VIEW";
    }
    if (name == "tab") {
        return "TOP / BOTTOM";
    }
    if (name == "tabr") {
        return "T / B SWAPPED";
    }
    if (name == "int") {
        return "INTERLACED";
    }
    if (name == "intr") {
        return "INT. SWAPPED";
    }
    if (name == "viewer") {
        return "PHONE VIEWER";
    }
    return "OFF";
}

std::string StereoOptions::viewer_name(std::string_view viewer, int lens_k1,
                                       int lens_k2) {
    if (viewer == "generic") {
        return "GENERIC";
    }
    if (viewer == "cardboard1") {
        return "CARDBOARD";
    }
    if (viewer == "cardboard2") {
        return "CARDBOARD 2";
    }
    if (viewer == "flat") {
        return "NO LENS";
    }

    std::ostringstream out;
    out << "CUSTOM " << std::fixed << std::setprecision(2)
        << static_cast<float>(lens_k1) / 100.0f << ' '
        << static_cast<float>(lens_k2) / 100.0f;
    return out.str();
}

}  // namespace skynet::menu
