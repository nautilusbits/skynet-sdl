#pragma once

// Port of SkyNet.Game/Automap/AutomapLight.cs: the automap's light
// (SKYNET.EXE v1.01). DOS adds one directional light, FUN_0014d7f7(-0x400,
// 0x2000, 0x1000) of intensity 24 (of 32), indoors too, and turns the haze off;
// the map's own lights are not in it. Each face is shaded by it to one row of
// the shade table.
//
//   light v (mostly from above, a little from the south-west)
//   row = (ambient + 24/32 * max(0, n . towards light)) * 63, at most 63
//
// The ambient's share is a guess (DOS's DAT_00064b11 is not decoded).

#include <cstdint>

#include "retroeng/core/math.h"
#include "retroeng/render/material.h"

namespace skynet {

enum class Detail;

}  // namespace skynet

namespace skynet::automap {

using retroeng::Vec3;

/// How the automap fills its faces: textured (RENDER DETAIL HIGH) or one
/// colour per texture (LOW / MED: DOS's face mode 4).
enum class AutomapStyle { Textured, Flat };

class AutomapLight {
public:
    /// The light's intensity over DOS's cap (0x18 of 0x20).
    static constexpr float intensity = 24.0f / 32.0f;
    /// The share of full light a face turned away keeps (guess).
    static constexpr float ambient = 0.5f;

    /// Towards the light in the port's axes: DOS's vector (Y down, Z north) is
    /// its travel.
    static const Vec3& towards_light();

    /// The row of a face turned away from the light.
    static int ambient_row();

    /// The shade row of a face with `normal` (zero: as if facing the light).
    static std::uint8_t shade(const Vec3& normal);

    /// The fill of RENDER DETAIL `detail` (DOS's detail table 0x61a00: 4, 4,
    /// 8).
    static AutomapStyle style_of(Detail detail);

    /// The shade row of a brightness 0..1 (HazeTable's 64 steps).
    static int row_of(float brightness);

    /// `material` as the automap draws it, in both looks: by its shade rows
    /// alone, no lamps, no haze (DOS: FUN_0013dc00, cue off at 0x14a63c).
    static retroeng::render::Material unlit(
        retroeng::render::Material material);
};

}  // namespace skynet::automap
