#pragma once

// Port of SkyNet.Game/Mods/RobotReplacement.cs: a whole robot drawn as one
// skinned glTF model (docs/modding.md, Robot template): models/NAME.robot.glb
// for the robots built on DOS model NAME, in the robot's own space (Y up, ahead
// -Z, world units, no sidecar). Its joints seg<i>_<MODEL> follow the segments'
// turns; its clips are picked by the AIS block playing (RobotAnims). Materials
// read as a prop's (ReplacementSurface): base colour, normal,
// metallic-roughness, occlusion and emissive maps; tangents are the file's,
// else made from the texture coordinates.

#include <memory>
#include <string>
#include <vector>

#include "retroeng/core/animated_model.h"
#include "assets/mods/animated_lods.h"
#include "assets/mods/replacement_surface.h"

namespace retroeng {
class VirtualFileSystem;
}

namespace skynet::mods {

struct RobotReplacement {
    /// The file name's suffix before .glb.
    static constexpr const char* suffix = ".robot";

    explicit RobotReplacement(AnimatedLods lods_);

    std::string path;
    /// The template with its levels of detail (NAME.robot.lodN.glb).
    AnimatedLods lods;
    /// The template's model (with any level merged onto it).
    const retroeng::AnimatedModel& model() const { return lods.model(); }
    /// Per model material.
    std::vector<ReplacementSurface> surfaces;

    /// models/NAME.robot.glb from `vfs`; null when missing or broken (logged).
    static std::shared_ptr<RobotReplacement> load(
        retroeng::VirtualFileSystem& vfs, const std::string& name);
};

}  // namespace skynet::mods
