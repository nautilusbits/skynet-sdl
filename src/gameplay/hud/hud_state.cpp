#include "gameplay/hud/hud_state.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>

namespace skynet::hud {

HudState HudState::empty() {
    HudState state;
    state.max_health = static_cast<float>(HudRecords::soldier_health);
    state.primary_record = -1;
    state.primary_ammo = -1;
    state.secondary_record = -1;
    state.secondary_ammo = -1;
    state.bearing = -1;
    return state;
}

int HudRecords::pool_record(int pool) {
    switch (pool) {
        case 5:
            return 14;
        case 6:
            return 15;
        case 2:
            return 16;
        case 8:
            return 18;
        case 9:
            return 19;
        default:
            return -1;
    }
}

int HudRecords::vehicle_second_record(HudVehicle vehicle) {
    switch (vehicle) {
        case HudVehicle::Jeep:
            return 25;
        case HudVehicle::Hk:
            return 22;
        default:
            return -1;
    }
}

std::optional<std::string> HudFormat::primary_count(int ammo) {
    if (ammo < 0) {
        return std::nullopt;
    }
    return std::to_string(std::min(ammo, 9999));
}

std::optional<std::string> HudFormat::secondary_count(int count) {
    if (count < 0) {
        return std::nullopt;
    }
    return std::to_string(std::min(count, 999));
}

std::optional<std::string> HudFormat::countdown(float left) {
    // The countdown's two digits (FUN_00146b00 with 2).
    constexpr int most = 99;
    constexpr int text_size = 32;
    if (left < 0.0f) {
        return std::nullopt;
    }

    const int shown = std::clamp(
        static_cast<int>(std::ceil(left - 0.5f)), 0, most);
    char text[text_size];
    std::snprintf(text, sizeof text, "Detonation in:%02d secs.", shown);
    return std::string(text);
}

int HudFormat::rad_frame(float dose) {
    return dose < 1.0f ? 0 : dose < 35.0f ? 1 : 2;
}

int HudFormat::bar_fill(float fraction) {
    const float v = std::isnan(fraction)
                        ? 0.0f
                        : std::clamp(fraction, 0.0f, 1.0f);
    const int filled = std::clamp(
        static_cast<int>(
            std::floor(static_cast<float>(bar_width) * v + 0.5f)),
        0, bar_width);
    return v > 0.0f && filled < 1 ? 1 : filled;
}

int HudFormat::compass_scroll(int bearing) {
    return (-148 * (bearing & 0x7FF) + 1024) >> 11;
}

int HudFormat::bearing(float clockwise_radians, int north_degrees) {
    constexpr float tau = 6.28318530717958647692f;
    const float turn = clockwise_radians / tau;
    const float wrapped = turn - std::floor(turn);
    const int units = static_cast<int>(std::floor(wrapped * 2048.0f));
    const int north = std::clamp(north_degrees, 0, 359);
    return (units + ((north << 11) / 360)) & 0x7FF;
}

}  // namespace skynet::hud
