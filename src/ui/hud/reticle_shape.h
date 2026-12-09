#pragma once

// Port of SkyNet.Game/Hud/ReticleShape.cs: CROSHAIR.IMG's pixels as drawing
// elements, in art pixels from the art's centre (the Godot port's
// crosshair.gd _reticle_shape), so the hi-res set can draw DOS's shape crisp
// at any resolution: arcs, runs of pixels on the one circle most pixels share,
// and rects, every other pixel as row runs merged downwards.

#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

#include "retroeng/render/rectangle.h"

namespace skynet::hud {

using retroeng::render::RectF;

/// How the vehicle reticle is drawn: the art's own pixels blown up, or its
/// shape as vectors.
enum class ReticleDraw { ScaledArt, Vectors };

/// Whether the data has the 640 x 480 HUD art (MDMDHRES.BSA's CROSHAIR.IMG).
enum class HiresArt { Missing, Present };

/// One run of pixels on a circle round the art's centre: radius and angles
/// (radians, y down).
struct ReticleArc {
    float radius = 0.0f;
    float from = 0.0f;
    float to = 0.0f;

    bool operator==(const ReticleArc& other) const {
        return radius == other.radius && from == other.from &&
               to == other.to;
    }
};

class ReticleShape {
public:
    /// The shape of a width x height image whose non-zero pixels are the
    /// reticle.
    static ReticleShape from(int width, int height,
                             const std::uint8_t* pixels,
                             std::size_t count);

    const std::vector<ReticleArc>& arcs() const { return arcs_; }
    const std::vector<RectF>& rects() const { return rects_; }

private:
    ReticleShape(std::vector<ReticleArc> arcs, std::vector<RectF> rects)
        : arcs_(std::move(arcs)), rects_(std::move(rects)) {}

    std::vector<ReticleArc> arcs_;
    std::vector<RectF> rects_;
};

}  // namespace skynet::hud
