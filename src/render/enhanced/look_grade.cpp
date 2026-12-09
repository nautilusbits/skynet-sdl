#include "render/enhanced/look_grade.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace skynet::enhanced {

using retroeng::render::ColourGrade;

namespace {

constexpr int channels = 4;
constexpr std::uint8_t opaque = std::numeric_limits<std::uint8_t>::max();

/// Rec. 709 luma weights.
const Vec3 luma_weights{0.2126f, 0.7152f, 0.0722f};

/// C#'s MathF.Round: halves to even (nearbyint's default rounding).
std::uint8_t to_byte(float value) {
    return static_cast<std::uint8_t>(
        std::nearbyint(std::clamp(value, 0.0f, 1.0f) * opaque));
}

std::shared_ptr<const ColourGrade> build(const Vec3& shadows,
                                         const Vec3& mids) {
    const std::vector<std::uint8_t> pixels =
        LookGrade::strip(LookGrade::size, [&](const Vec3& c) {
            return LookGrade::apply(c, shadows, mids);
        });
    return std::make_shared<const ColourGrade>(
        ColourGrade::from_strip(pixels.data(), pixels.size(), LookGrade::size));
}

}  // namespace

const std::shared_ptr<const ColourGrade>& LookGrade::of(LightPreset preset) {
    static const std::shared_ptr<const ColourGrade> interior =
        build(interior_shadows(), interior_mids());
    static const std::shared_ptr<const ColourGrade> night =
        build(night_shadows(), night_mids());
    static const std::shared_ptr<const ColourGrade> dusk =
        build(dusk_shadows(), dusk_mids());
    switch (preset) {
        case LightPreset::Night:
            return night;
        case LightPreset::Dusk:
            return dusk;
        case LightPreset::Interior:
            break;
    }
    return interior;
}

Vec3 LookGrade::apply(const Vec3& colour, const Vec3& shadows,
                      const Vec3& mids) {
    // The S-curve: a share of the smoothstep c^2 (3 - 2c).
    const Vec3 smooth{colour.x * colour.x * (3.0f - 2.0f * colour.x),
                      colour.y * colour.y * (3.0f - 2.0f * colour.y),
                      colour.z * colour.z * (3.0f - 2.0f * colour.z)};
    const Vec3 curved = colour + (smooth - colour) * contrast;
    const float luma = dot(curved, luma_weights);
    const float dark = (1.0f - luma) * (1.0f - luma) *
                       std::clamp(luma / black_fade, 0.0f, 1.0f);
    const float mid = 4.0f * luma * (1.0f - luma);
    const Vec3 graded = curved + shadows * dark + mids * mid;
    return Vec3{std::clamp(graded.x, 0.0f, 1.0f),
                std::clamp(graded.y, 0.0f, 1.0f),
                std::clamp(graded.z, 0.0f, 1.0f)};
}

std::vector<std::uint8_t> LookGrade::strip(
    int side, const std::function<Vec3(const Vec3&)>& grade) {
    const int width = side * side;
    std::vector<std::uint8_t> pixels(
        static_cast<std::size_t>(width * side * channels));
    const float step = 1.0f / static_cast<float>(side - 1);
    for (int g = 0; g < side; ++g) {
        for (int b = 0; b < side; ++b) {
            for (int r = 0; r < side; ++r) {
                const Vec3 c = grade(Vec3{static_cast<float>(r) * step,
                                          static_cast<float>(g) * step,
                                          static_cast<float>(b) * step});
                const auto at = static_cast<std::size_t>(
                    (g * width + b * side + r) * channels);
                pixels[at] = to_byte(c.x);
                pixels[at + 1] = to_byte(c.y);
                pixels[at + 2] = to_byte(c.z);
                pixels[at + 3] = opaque;
            }
        }
    }
    return pixels;
}

}  // namespace skynet::enhanced
