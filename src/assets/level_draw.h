#pragma once

// Port of SkyNet.Game/Level.cs's LevelDraw, Motion and Level.CasterOf (git
// 18509ee5): which of a level's draws promise the lamps' still shadow maps
// the same draw every frame (Caster::Static). Its own header so StaticBatch
// and Terrain can take it without level.h.

#include "retroeng/core/math.h"
#include "retroeng/render/material.h"

namespace skynet {

/// What a level draws, for its shadow casters' promise (caster_of).
enum class LevelDraw { World, Ground, Mover, Sprite, Replacement, Robot };

/// Whether a draw has kept its pose for rest_frames frames.
enum class Motion { Moving, AtRest };

/// Frames a mover keeps its pose before it counts as at rest (half a second
/// at 60 Hz: a slow door doesn't flip between still and moving).
constexpr int rest_frames = 30;

/// A draw's shadow caster: Caster::Static (its depth kept in the lamps' still
/// maps) for the world mesh and the ground, the same every frame, and a mover
/// (door, crate, lift) Motion::AtRest: one that starts moving leaves the still
/// maps, which the engine then draws again. A texture of more than one
/// `frames` changes the draw, as do billboards, replacements' levels of
/// detail and robots: dynamic.
inline retroeng::render::Caster caster_of(LevelDraw draw, int frames = 1,
                                          Motion motion = Motion::Moving) {
    using retroeng::render::Caster;
    if (frames > 1) {
        return Caster::Dynamic;
    }
    if (draw == LevelDraw::World || draw == LevelDraw::Ground) {
        return Caster::Static;
    }
    if (draw == LevelDraw::Mover && motion == Motion::AtRest) {
        return Caster::Static;
    }
    return Caster::Dynamic;
}

/// Whether a level has the sun's (the moon's) shadow cascades.
enum class Sky { Indoors, Outdoors };

/// Outdoors, robots and wrecks farther than this from the eye cast no shadow:
/// about the end of the sun's second cascade (sqrt(600 x a far clip near
/// 9000) ~ 2300 units). MAP.010's roof: its robots' 1,200 shadow draws,
/// mostly into the far cascades, cost 2.4 ms of CPU.
constexpr float robot_shadow_reach = 2000.0f;

/// Whether a robot or a wreck at `at` is drawn Material::shadowless for an
/// eye at `eye`: outdoors past robot_shadow_reach. The engine's one flag keeps
/// it out of the lamps' maps too; indoors (no sun) every robot casts.
inline bool robot_shadowless(Sky sky, const retroeng::Vec3& at,
                             const retroeng::Vec3& eye) {
    if (sky == Sky::Indoors) {
        return false;
    }
    return (at - eye).length_squared() >
           robot_shadow_reach * robot_shadow_reach;
}

}  // namespace skynet
