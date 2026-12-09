#pragma once

// Port of SkyNet.Game/Enhanced/LookGrade.cs: the enhanced look's colour grade
// per preset (Lighting::grade): a subtle film look built in code as a LUT
// strip, one cached ColourGrade per preset (the renderer uploads a grade when
// its instance changes).
//
//   interior: slightly cool mids and shadows, neutral highlights
//   night:    cool blue shadows, neutral highlights
//   dusk:     warm mids, a touch of warmth in the shadows
//   all:      a gentle S-curve (AgX flattens the darks a little)

#include <cstdint>
#include <functional>
#include <memory>
#include <vector>

#include "retroeng/core/math.h"
#include "retroeng/render/colour_grade.h"
#include "render/enhanced/look_lighting.h"

namespace skynet::enhanced {

class LookGrade {
public:
    /// Entries a side: a strip of `size` squares, each size x size.
    static constexpr int size = 32;

    /// The S-curve's strength: the share of a smoothstep blended in (0: none).
    static constexpr float contrast = 0.12f;

    /// The shadow tint fades in from black up to this luma: black stays black
    /// (the night sky was a dark blue).
    static constexpr float black_fade = 0.06f;

    /// The tints (sRGB offsets at full weight): shadows weighted by
    /// (1 - luma)^2, mids by 4 luma (1 - luma); highlights get none, so white
    /// stays white.
    static Vec3 interior_shadows() { return {-0.008f, 0.0f, 0.010f}; }
    static Vec3 interior_mids() { return {-0.005f, 0.0f, 0.006f}; }
    static Vec3 night_shadows() { return {-0.012f, -0.002f, 0.026f}; }
    static Vec3 night_mids() { return {-0.006f, 0.0f, 0.010f}; }
    static Vec3 dusk_shadows() { return {0.012f, 0.0f, -0.010f}; }
    static Vec3 dusk_mids() { return {0.030f, 0.010f, -0.028f}; }

    /// The preset's grade: the same instance every call.
    static const std::shared_ptr<const retroeng::render::ColourGrade>& of(
        LightPreset preset);

    /// The grade of one sRGB colour: the S-curve, then the shadow and mid
    /// tints.
    static Vec3 apply(const Vec3& colour, const Vec3& shadows,
                      const Vec3& mids);

    /// A strip (RGBA, 8 bits a channel, rows from the top) of `grade`: `side`
    /// squares side by side, one per blue step; in a square red runs across,
    /// green down. Width side^2, height side.
    ///
    ///   +------+------+-----+--------+
    ///   | b=0  | b=1  | ... | b=n-1  |   pixel (b n + r, g) = grade(r, g, b) / (n - 1)
    ///   +------+------+-----+--------+
    static std::vector<std::uint8_t> strip(
        int side, const std::function<Vec3(const Vec3&)>& grade);
};

}  // namespace skynet::enhanced
