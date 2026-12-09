#pragma once

// Port of SkyNet.Game/Mods/ModelReplacement.cs: a mod's models/NAME.json, the
// sidecar of models/NAME.glb (docs/modding.md): how the glTF model (Y up,
// metres by convention) is turned, sized and placed in the DOS model's own
// space (Y up, world units), and which DOS frames it covers. Every key is
// optional. ModelReplacement is a DOS model's replacement: the glTF model, its
// sidecar and its materials' colours ready to upload (decoded once, shared by
// every level).

#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "retroeng/core/gltf.h"
#include "retroeng/core/math.h"
#include "formats/bytes.h"
#include "assets/mods/lod_settings.h"
#include "assets/mods/replacement_surface.h"

namespace retroeng {
class VirtualFileSystem;
}  // namespace retroeng

namespace skynet::mods {

using retroeng::Mat4;
using retroeng::Vec3;

/// How a replacement model is sized against the DOS model it stands in for.
enum class ModelFit { None, Height, Width, Box, Stretch };

/// Which point of the replacement goes where on the DOS model.
enum class ModelAlign { Base, Centre, Origin };

/// A mod's models/NAME.json: the sidecar of models/NAME.glb.
struct ModelSidecar {
    /// A glTF file of a "frameModels" entry and the DOS frames it stands in
    /// for.
    struct FrameModel {
        std::string model;
        std::vector<int> frames;
        bool all = false;

        bool covers(int frame) const;
    };

    /// Rotation in degrees about X, then Y, then Z, applied to the glTF model
    /// first.
    Vec3 rotation;
    /// Sizing to the DOS model's box (after the rotation): its height, its
    /// larger horizontal side, the whole box (the smallest of the three
    /// ratios: it fits inside), each axis to the box's (stretch: the box
    /// exactly, proportions not kept), or none.
    ModelFit fit = ModelFit::Height;
    /// A factor after the fit; with ModelFit::None, world units per glTF unit.
    float scale = 1.0f;
    /// Bottom centre on the DOS box's bottom centre, centre on centre, or the
    /// glTF origin on the DOS model's origin.
    ModelAlign align = ModelAlign::Base;
    /// World units added last, in the DOS model's space (Y up).
    Vec3 offset;
    /// The DOS model's animation frames it stands in for (static props: frame
    /// 0); see all_frames().
    std::vector<int> frames{0};
    /// "frames": "all": it stands in for every frame (frames() is then empty).
    bool all_frames = false;
    /// "frameModels": other glTF files of the mod's models/ folder (named
    /// without the extension) standing in for some DOS frames each, in the
    /// order given (the first that covers a frame wins, before this model).
    std::vector<FrameModel> frame_models;
    /// "lod": when the model's levels of detail are drawn (LodSettings). The
    /// levels themselves (models/NAME.lodN.glb) are not read yet.
    LodSettings lod;

    /// The longest frame range a sidecar may name ("0-9999" is refused).
    static constexpr int max_frame_range = 1024;

    /// The sidecar a model without one gets.
    static ModelSidecar defaults();

    /// Reads a sidecar; an unknown key or a bad value throws std::runtime_error
    /// (the C# FormatException).
    static ModelSidecar parse(formats::ByteSpan json);
    static ModelSidecar parse(std::string_view json);

    /// The glTF model's space to the DOS model's (row vectors): the rotation,
    /// the fit and scale, the alignment, the offset. `dos` is the DOS model's
    /// box (frame 0, Y up).
    Mat4 placement(const retroeng::GltfModel& gltf,
                   const std::pair<Vec3, Vec3>& dos) const;
};

/// A DOS model's replacement from a mod.
struct ModelReplacement {
    std::string name;
    retroeng::GltfModel model;
    ModelSidecar sidecar;
    /// Per glTF material; the last one is the default material (a primitive
    /// with none).
    std::vector<ReplacementSurface> surfaces;
    /// The "frameModels" that read, in the sidecar's order (placed as this
    /// model is).
    std::vector<std::pair<ModelSidecar::FrameModel, std::shared_ptr<ModelReplacement>>>
        frame_models;
    /// The levels of detail from 1 (models/NAME.lodN.glb), placed and drawn
    /// with this model's sidecar and surfaces.
    std::vector<std::shared_ptr<ModelReplacement>> lods;
    /// A level of detail's materials to this model's surfaces (-1: the default
    /// material); empty: the model's own.
    std::vector<int> material_map;

    /// The surface a primitive draws with.
    int surface_of(const retroeng::GltfPrimitive& primitive) const {
        if (primitive.material < 0) {
            return static_cast<int>(surfaces.size()) - 1;
        }

        // A level of detail draws with its main model's surfaces, matched by
        // material.
        if (material_map.empty()) {
            return primitive.material;
        }

        const int mapped =
            primitive.material < static_cast<int>(material_map.size())
                ? material_map[static_cast<std::size_t>(primitive.material)]
                : -1;
        return mapped >= 0 ? mapped : static_cast<int>(surfaces.size()) - 1;
    }

    /// Each of a level's materials as the index of the main model's of the same
    /// name, else of the same index (-1: none).
    static std::vector<int> material_map_of(
        const std::vector<retroeng::GltfMaterial>& level,
        const std::vector<retroeng::GltfMaterial>& main);

    /// Whether this model itself stands in for DOS frame `frame`.
    bool covers(int frame) const;

    /// What stands in for DOS frame `frame`: the first frame model that covers
    /// it, else this model if it does; null: the DOS frame is drawn. The frame
    /// models live in `frame_models`.
    const ModelReplacement* for_frame(int frame) const;

    /// models/NAME.glb (or .gltf) and its sidecar; null when no mod has one or
    /// it does not read (logged once).
    static std::shared_ptr<ModelReplacement> load(
        retroeng::VirtualFileSystem& vfs, const std::string& name);

    /// As above, placed by the given sidecar and reading no NAME.json: a view
    /// model's JSON is a ViewModelSidecar, not a prop sidecar.
    static std::shared_ptr<ModelReplacement> load(
        retroeng::VirtualFileSystem& vfs, const std::string& name,
        const ModelSidecar& sidecar);

private:
    /// The files a glTF names, read once for every model that shares them
    /// (one atlas for 41 frames); a missing file is kept as nullopt.
    using FileCache =
        std::map<std::string, std::optional<std::vector<std::uint8_t>>>;

    /// One glTF file and its sidecar (`sidecar`: given for a frame model, the
    /// main model's). `files`: see FileCache; null: read each time. `look`:
    /// a frame's main model, whose surfaces it draws with when both have the
    /// same materials and images (not decoded again).
    static std::shared_ptr<ModelReplacement> load(
        retroeng::VirtualFileSystem& vfs, const std::string& name,
        const std::optional<ModelSidecar>& sidecar, FileCache* files = nullptr,
        const ModelReplacement* look = nullptr);
};

}  // namespace skynet::mods
