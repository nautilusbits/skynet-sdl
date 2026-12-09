#pragma once

// The FLAT look's shading: a surface's grey from its normal against one fixed
// light, baked into vertex colours (the original look's shader multiplies a
// flat colour by them). A model's faces are lit alike on either side (no
// winding needed); the ground's upward normals only on their lit side, so
// its slopes away from the light read darker.
//
//   floor (normal +Y)  ~0.87   bright
//   wall facing X      ~0.71
//   wall facing Z      ~0.51   darkest of the three

#include <cstdint>
#include <vector>

#include "retroeng/core/math.h"
#include "retroeng/render/vertex.h"

namespace skynet::editor {

/// Which side of a surface the light reaches.
enum class Facing { EitherSide, FrontOnly };

class FlatShade {
public:
    /// The light's way (normalised before use): from above, east and a
    /// little south, so floors, X walls and Z walls each get their grey.
    static constexpr retroeng::Vec3 light{0.55f, 0.8f, 0.25f};
    /// The grey a face edge-on to the light keeps.
    static constexpr float ambient = 0.35f;

    /// 0..1: ambient plus the rest by N.L (EitherSide: |N.L|); a zero
    /// normal: ambient.
    static float level(const retroeng::Vec3& normal,
                       Facing facing = Facing::EitherSide);

    /// `level` as an opaque grey vertex colour.
    static std::uint32_t colour(float level);

    /// One vertex per triangle corner, each triangle coloured by its face
    /// normal (crisp edges); triangles naming a missing vertex are dropped.
    static std::vector<retroeng::render::Vertex> faces(
        const std::vector<retroeng::render::Vertex>& vertices,
        const std::vector<std::uint32_t>& indices);

    /// Each vertex coloured by its own normal, lit on its front (smooth
    /// ground); one without a normal as level ground.
    static void smooth(std::vector<retroeng::render::Vertex>& vertices);
};

}  // namespace skynet::editor
