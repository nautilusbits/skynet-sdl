#pragma once

// The bullet strikes and explosions WeaponRenderer catches for a frame
// (WeaponRenderer.cs's PuffPose and BlastPose records). Kept apart from
// weapon_renderer.h so the enhanced look's ImpactEffects can take them without
// the renderer's own dependencies.

#include "retroeng/core/math.h"

namespace skynet::weapons {

/// A bullet strike as caught for a frame (BulletPuff).
struct PuffPose {
    retroeng::Vec3 at;
    retroeng::Vec3 normal;
    retroeng::Vec3 incoming;
    bool metal = false;
    float scale = 1.0f;
    int seed = 0;
    float age = 0.0f;
};

/// An explosion as caught for a frame (BlastCloud).
struct BlastPose {
    retroeng::Vec3 at;
    float radius = 0.0f;
    int seed = 0;
    float age = 0.0f;
};

}  // namespace skynet::weapons
