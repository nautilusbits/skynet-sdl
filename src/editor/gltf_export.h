#pragma once

// Port of SkyNet.Edit/GltfExport.cs: DOS .3D models to glTF 2.0 binaries
// (editor-tools plan, T2), for modders to open in Blender and make a
// models/NAME.glb replacement (docs/modding.md, Models).
//
//   NAME.3D -> mesh: one primitive per texture word (faces unwelded, fans
//              counter-clockwise, Y up, world units) -> material: TEXTURE.NNN
//              record as PNG (palette, index 0 alpha 0) or a flat palette
//              colour
//   frames 1..N-1 -> morph targets (position deltas from frame 0) ->
//              animation "frames": STEP weights, frame k shown at
//              k / FramesPerSecond s (Blender: shape keys + an action)
//
// A robot with segments is also written as NAME.robot.glb, the template of a
// one-file skinned robot:
//
//   segments (depth first, root first, depth <= 4) -> joints "seg<i>_<MODEL>",
//              rest pose = offset and yaw*pitch*roll as Enemy places them
//   every segment's faces -> one mesh "NAME", placed at rest, each vertex
//              skinned to its segment (weight 1)
//   root frames 1..N-1 -> morph targets (other segments' targets are zeros:
//              DOS animates the root only)
//   AIS blocks -> clips named as the Model Viewer names them (walk, loop,
//              fire 2, once 1...): STEP morph weights at the block's fps, every
//              joint keyed at its rest pose (for the modder to replace)
//
// UVs are frame 0's (glTF morphs move positions only). The material is opaque,
// as DOS draws index 0 of a model's texture (the haze colour); the PNG keeps
// index 0 as alpha 0 for the modder.

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "retroeng/core/math.h"
#include "formats/ais_data.h"
#include "formats/game_data.h"
#include "formats/model3d.h"
#include "formats/palette.h"
#include "assets/mods/robot_replacement.h"
#include "assets/texture_store.h"

namespace skynet::editor {

/// Whether a robot's export carries the segments its enemy-table row hangs on
/// it.
enum class RobotSegments { Without, With };

class GltfExport {
public:
    static constexpr const char* extension = ".glb";
    /// The file of a robot with its segments: NAME.robot.glb beside NAME.glb.
    static constexpr const char* robot_suffix =
        mods::RobotReplacement::suffix;
    static constexpr const char* animation_name = "frames";
    /// The timeline's rate: DOS frames are stepped by the AIS scripts, not by
    /// a clock.
    static constexpr float frames_per_second = 10.0f;
    /// --export-gltf's folder when --export-dir is not given (under the
    /// current folder).
    static constexpr const char* default_dir = "gltf";
    /// --export-gltf's word for every model.
    static constexpr const char* all = "all";

    /// `data` and `ais` must outlive the exporter (ais may be null).
    GltfExport(const formats::GameData& data, const formats::AisData* ais);

    /// --export-gltf: model `which` (or "all") into `dir`; 0 when every one
    /// was written, 1 otherwise (each failure logged).
    static int run(const formats::GameData& data, const std::string& which,
                   const std::string& dir);

    /// The file name an export is written under.
    static std::string file_name(const std::string& name,
                                 RobotSegments segments);

    /// The robot type whose root model is `name` and that has segments; null
    /// when none.
    std::optional<formats::EnemyType> robot(const std::string& name) const;

    /// Writes NAME.glb into `dir`, and NAME.robot.glb when a robot is built
    /// on it with segments; returns the paths written (none: the model does
    /// not load).
    std::vector<std::string> write(const std::string& name,
                                   const std::string& dir);

    /// The model `name` (without .3D) as a .glb; null when it does not load.
    std::optional<std::vector<std::uint8_t>> to_glb(const std::string& name,
                                                    RobotSegments segments);

    /// Robot type `robot` as its template (NAME.robot.glb), whatever segments
    /// it has; null when its model does not load.
    std::optional<std::vector<std::uint8_t>> to_glb(
        const formats::EnemyType& robot);

    /// A robot joint's name: its depth-first segment index (root 0) and the
    /// segment's model in capitals ("seg2_HVYPLSM").
    static std::string joint_name(int index, const std::string& model);

private:
    struct Joint;
    class Job;

    /// Enemy.AddSegments's depth limit.
    static constexpr int max_segment_depth = 4;

    /// The game palette (loaded on first use); throws when there is none.
    formats::Palette& palette();

    /// The robot's segments as joints, depth first, the root (model `name`)
    /// first.
    std::vector<Joint> joints(const formats::EnemyType& robot,
                              const std::string& name,
                              const formats::Model3D& model);

    /// Placed as Enemy.AddSegments places them: offset (x, -y, -z) and
    /// Ry(yaw) * Rx(pitch) * Rz(-roll), for row vectors.
    void add_joints(const formats::EnemyType& type, int parent, int depth,
                    std::vector<Joint>& joints);

    /// A record as an RGBA PNG: palette colours, index 0 the haze colour at
    /// alpha 0 (as an Assets override writes it).
    std::vector<std::uint8_t> png(const formats::TextureRecord& record);

    /// A palette colour as a linear glTF base colour (the palette is sRGB).
    retroeng::Vec4 linear(int index);

    const formats::GameData& data_;
    const formats::AisData* ais_ = nullptr;
    TextureStore textures_;
    std::optional<formats::Palette> palette_;
};

}  // namespace skynet::editor
