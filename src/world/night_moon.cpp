// Port of SkyNet.Game/NightMoon.cs.

#include "world/night_moon.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <sstream>

#include "formats/map_file.h"
#include "world/dusk_maps.h"

namespace skynet {

void NightMoon::reset(MoonSky sky) {
    shown_ = sky == MoonSky::Shown;
    hits_ = 0;
    acceleration_ = 0;
    speed_ = 0;
    drop_ = 0;
}

MoonSky NightMoon::sky_of(int map, const formats::MapFile& file) {
    return file.is_outdoor() && !DuskMaps::contains(map) ? MoonSky::Shown
                                                     : MoonSky::None;
}

void NightMoon::tick(float dt) {
    // MathF.Round rounds halves to even, as std::nearbyint does in the default
    // rounding mode.
    const int step = static_cast<int>(std::nearbyint(dt * 65536.0f));
    speed_ += mul(acceleration_ >> 1, step);
    drop_ += mul(speed_, step);
    if (drop_ > landed) {
        acceleration_ = 0;
        speed_ = 0;
        hits_ = 0;
    }
}

int NightMoon::mul(int a, int b) {
    return static_cast<int>((static_cast<std::int64_t>(a) * b + 0x8000) >> 16);
}

retroeng::Vec3 NightMoon::dos_vector() const {
    return retroeng::Vec3{static_cast<float>(rest_x),
                          static_cast<float>(rest_y + drop_),
                          static_cast<float>(rest_z)};
}

retroeng::Vec3 NightMoon::direction() const {
    const retroeng::Vec3 d = dos_vector();
    return retroeng::Vec3{d.x, -d.y, -d.z}.normalized();
}

std::optional<retroeng::Vec2> NightMoon::offset(
    const retroeng::Vec3& forward, const retroeng::Vec3& right,
    const retroeng::Vec3& up) const {
    const retroeng::Vec3 d = direction();
    const float z = retroeng::dot(d, forward);
    if (z <= 1e-3f) {
        return std::nullopt;
    }
    return retroeng::Vec2{focal_x * retroeng::dot(d, right) / z,
                          focal_y * retroeng::dot(d, up) / z};
}

bool NightMoon::on_crosshair(const retroeng::Vec3& forward,
                             const retroeng::Vec3& right,
                             const retroeng::Vec3& up) const {
    if (!shown_) {
        return false;
    }
    const std::optional<retroeng::Vec2> o = offset(forward, right, up);
    return o && std::max(std::abs(o->x), std::abs(o->y)) <
                    static_cast<float>(hit_pixels);
}

bool NightMoon::shoot(const retroeng::Vec3& forward,
                      const retroeng::Vec3& right, const retroeng::Vec3& up) {
    if (!on_crosshair(forward, right, up)) {
        return false;
    }
    hit();
    return true;
}

void NightMoon::hit() {
    if (said) {
        said(text, colour);
    }
    ++hits_;
    if (hits_ >= hits_to_fall) {
        acceleration_ = fall_acceleration;
    }
}

void NightMoon::fall() {
    hits_ = std::max(hits_, hits_to_fall);
    acceleration_ = fall_acceleration;
}

std::string NightMoon::describe() const {
    if (!shown_) {
        return "No moon on this map (indoors or a dusk map)";
    }

    constexpr float radians_to_degrees =
        180.0f / 3.14159265358979323846f;
    std::ostringstream out;
    out << "moon: " << hits_ << " hits (" << hits_to_fall << " to fall), "
        << (down() ? "down below the horizon"
                   : falling() ? "falling" : "in the sky")
        << ", drop 0x" << std::hex << drop_ << " of 0x" << landed
        << ", speed 0x" << speed_ << std::dec << ", elevation ";
    out.setf(std::ios::fixed);
    out.precision(1);
    out << std::asin(direction().y) * radians_to_degrees << "°";
    return out.str();
}

}  // namespace skynet
