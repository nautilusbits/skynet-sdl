#pragma once

// Port of SkyNet.Game/Enemies/EnemyModels.cs: what the AI needs of a robot's
// .3D model (its frames, where the feet are, the frame-0 bounds and each
// frame's farthest vertex), and the models themselves (MDMDENMS.BSA first,
// then MDMDOBJS.BSA), parsed once each.

#include <map>
#include <memory>
#include <string>
#include <vector>

#include "retroeng/core/math.h"
#include "retroeng/physics/primitives.h"
#include "formats/game_data.h"
#include "formats/model3d.h"

namespace skynet::enemies {

/// What the AI needs of a robot's .3D: its frames, where the feet are (the
/// lowest vertex over the living frames, the first two thirds of a long strip:
/// a collapse pose reaches lower), the frame-0 bounds and, per frame, the
/// vertex farthest from the origin (a machine arm's claw).
struct EnemyModelInfo {
    std::string file;
    std::shared_ptr<const formats::Model3D> model;
    int frames = 0;
    float foot_y = 0.0f;
    retroeng::physics::Box bounds = retroeng::physics::Box::empty();
    std::vector<retroeng::Vec3> tips;
};

/// The robots' .3D models, parsed once each. Headless: the renderer builds its
/// meshes from the same Model3D. The returned info is owned by the cache (and
/// stays put), so keep the EnemyModels alive while using it.
class EnemyModels {
public:
    explicit EnemyModels(const formats::GameData* data) : data_(data) {}

    /// A model by file name ("T800PST.3D"); null when missing. With a `look`
    /// (a mod robot's, EnemyType::look) the model goes by that name: its
    /// ENHANCED replacement is models/LOOK.glb, the DOS file's other users keep
    /// theirs.
    const EnemyModelInfo* get(const std::string& file,
                              const std::string& look = "");

    /// Measures a parsed model for the AI.
    static EnemyModelInfo describe(
        const std::string& file,
        std::shared_ptr<const formats::Model3D> model);

private:
    const EnemyModelInfo* looked(const std::string& file,
                                 const std::string& look);
    static std::string lower(std::string text);

    const formats::GameData* data_;
    /// Keyed case-insensitively; a null entry is a model already found
    /// missing.
    std::map<std::string, std::shared_ptr<EnemyModelInfo>> cache_;
};

}  // namespace skynet::enemies
