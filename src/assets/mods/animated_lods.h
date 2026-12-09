#pragma once

// Port of SkyNet.Game/Mods/AnimatedLods.cs: an animated model (a skinned robot
// template, an animated sprite model) and its levels of detail as one model, so
// that one AnimatedInstance poses them all: the engine draws a mesh only with
// an instance of its own model.
//
//   NAME.robot.glb      --> nodes, skins, materials, clips, parts 0..n-1
//                                                       level 0: parts 0..n-1
//   NAME.robot.lod1.glb --> its parts, onto the main nodes and skins
//                                                       level 1: parts n..m-1
//                                             (+ main parts with morphs)
//
// A level's file must have the main file's joints (by node name); its parts with
// morph targets are left out and the main ones drawn instead (decimation keeps
// no shapes).

#include <memory>
#include <string>
#include <vector>

#include "retroeng/core/animated_model.h"
#include "retroeng/core/math.h"
#include "retroeng/render/culling.h"
#include "assets/mods/lod_settings.h"

namespace skynet::mods {

class AnimatedLods {
public:
    /// `main` alone: one level, every part of it.
    static AnimatedLods single(
        std::shared_ptr<const retroeng::AnimatedModel> main,
        const LodSettings& settings);

    /// `main` with `levels` (coarser in order) merged; a level that does not
    /// fit (another skeleton) is logged and ends the list, so it is not drawn.
    /// `path`: for the log.
    static AnimatedLods merge(
        std::shared_ptr<const retroeng::AnimatedModel> main,
        const std::vector<const retroeng::AnimatedModel*>& levels,
        const LodSettings& settings, const std::string& path);

    /// The main model with every level's parts after its own.
    const retroeng::AnimatedModel& model() const { return *model_; }

    /// Whether a level was merged: the model is not the main one.
    bool merged() const { return merged_; }

    const LodSettings& settings() const { return settings_; }

    int levels() const { return static_cast<int>(parts_.size()); }

    /// The parts `level` draws (clamped to the coarsest).
    const std::vector<int>& parts(int level) const;

    /// The level to draw posed in `bounds` (the model's space) placed by
    /// `world`, now drawing `current` (-1: none yet).
    int pick(int current, const LodView& view, const retroeng::Mat4& world,
             const retroeng::render::Bounds& bounds) const;

private:
    AnimatedLods() = default;

    std::shared_ptr<const retroeng::AnimatedModel> model_;
    /// Whether `model_` holds merged levels (else the main model alone).
    bool merged_ = false;
    std::vector<std::vector<int>> parts_;
    LodSettings settings_;
};

}  // namespace skynet::mods
