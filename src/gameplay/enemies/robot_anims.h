#pragma once

// Port of SkyNet.Game/Enemies/RobotAnims.cs: the AIS animation blocks a robot
// type's script starts, named by what their flags make them ("fire", "walk",
// "loop", "once", "pose"), as the Model Viewer lists them and a robot's glTF
// template names its clips (docs/modding.md, Robot template).

#include <string>
#include <vector>

#include "formats/ais_data.h"

namespace skynet::enemies {

/// One AIS animation block a robot's script starts, named by what its flags
/// make it.
struct RobotAnim {
    std::string name;
    formats::AisAnimBlock block;

    bool operator==(const RobotAnim& other) const {
        return name == other.name && block == other.block;
    }
};

class RobotAnims {
public:
    static constexpr int walker_state = 7;

    /// The blocks `type`'s script can start, in the order it reaches them,
    /// named by their flags: "fire" (firing pose), "walk" (a walker's loop),
    /// "loop", "once" (one-shot), "pose"; repeats numbered. Empty for a type
    /// with no script.
    static std::vector<RobotAnim> of(const formats::AisData& ais,
                                     const formats::EnemyType* type);

    /// The role of a block: "fire", "walk", "loop", "once" or "pose".
    static std::string role_of(const formats::AisAnimBlock& block, int state);
};

}  // namespace skynet::enemies
