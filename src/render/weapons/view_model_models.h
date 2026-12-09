#pragma once

// Port of SkyNet.Game/Mods/ViewModelModels.cs: the guns in hand a mod draws as
// glTF models in the enhanced look: models/viewmodels/NAME.glb (or .gltf) and
// its optional sidecar models/viewmodels/NAME.json, NAME the weapon's name
// (WeaponTable::names(), spaces as underscores). Read from the mounted mods on
// first use, again after a remount; a file that does not read is logged and the
// gun keeps its DOS art.
//
//   models/viewmodels/UZI.glb -> drawn(1, enhanced) -> ViewModelModel
//                                drawn(1, original) -> null -> WEAPON01.CFA

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "retroeng/core/math.h"
#include "assets/mods/model_replacement.h"

namespace skynet::weapons {

/// A mod's models/viewmodels/NAME.json, the sidecar of the gun in hand
/// NAME.glb: where the model sits in the camera's space (world units, Y up,
/// ahead -Z, the box centre placed), its size and turn, and how it moves. Every
/// key is optional.
struct ViewModelSidecar {
    /// Where the model's box centre sits, from the eye (x right, y up, z ahead
    /// is -).
    retroeng::Vec3 offset{6.0f, -9.0f, -24.0f};
    /// World units per glTF unit; 0: the longest side is fit_length.
    float scale = 0.0f;
    /// Degrees about X, then Y, then Z, applied first (the barrel must point
    /// along -Z).
    retroeng::Vec3 rotation;
    /// World units a shot pushes the gun back at the kick's peak.
    float recoil_back = 2.0f;
    /// Degrees a shot lifts the muzzle at the kick's peak.
    float recoil_pitch = 5.0f;
    /// Degrees of the pipe's swing (the melee record only).
    float swing = 70.0f;
    /// World units of the idle sway (0: none).
    float sway = 0.25f;

    /// offset on a 16:9 view (the panel takes more of its height); none: the
    /// same.
    std::optional<retroeng::Vec3> offset_wide;
    /// The point (model space) the kick, the swing and the sway turn about;
    /// none: the box centre.
    std::optional<retroeng::Vec3> pivot;
    /// The muzzle (model space): a shot's first frame draws the DOS flash
    /// there; none: no flash.
    std::optional<retroeng::Vec3> muzzle;
    /// The flash's size at the muzzle (world units).
    float flash_size = 6.0f;
    /// The light every surface has at least, as a share of its base colour
    /// added to its emission (0..1): the DOS art is full-bright, a night map
    /// would leave the gun black.
    float min_light = 0.35f;

    /// The view's aspects offset_for() slides between: the DOS screen's and a
    /// wide screen's.
    static constexpr float narrow_aspect = 4.0f / 3.0f;
    static constexpr float wide_aspect = 16.0f / 9.0f;

    /// Where the box centre sits on a view of `aspect` (width / height):
    /// offset at 4:3 and narrower, offset_wide at 16:9 and wider, between them
    /// in step.
    retroeng::Vec3 offset_for(float aspect) const;

    /// The sidecar a model without one gets.
    static ViewModelSidecar defaults();

    /// Reads a sidecar; an unknown key or a bad value throws std::runtime_error
    /// (the C# FormatException).
    static ViewModelSidecar parse(std::string_view json);
};

/// A held gun's 3D model from a mod: the glTF model (its materials as a prop
/// replacement's), its sidecar and its box in its own space.
struct ViewModelModel {
    int record = 0;
    std::shared_ptr<const mods::ModelReplacement> model;
    ViewModelSidecar sidecar;
    /// The model's box at rest, in its own space.
    retroeng::Vec3 box_min;
    retroeng::Vec3 box_max;
};

class ViewModelModels {
public:
    static constexpr const char* folder = "models/viewmodels/";

    /// The file name (without extension) of a held record: "UZI",
    /// "ASSAULT_RIFLE"; nullopt for what has no 3D view-model: the motion
    /// detector, the thrown items and the vehicle guns.
    static std::optional<std::string> file_name(int record);

    /// The model drawn for the held `record`; null: its DOS art (always in the
    /// original look).
    static std::shared_ptr<const ViewModelModel> drawn(int record,
                                                       bool enhanced);

private:
    /// The models and the records tried, read again when the mods change.
    struct Loaded {
        std::shared_ptr<retroeng::VirtualFileSystem> files;
        std::vector<std::shared_ptr<const ViewModelModel>> models;
        std::vector<bool> read;
    };

    static std::shared_ptr<const ViewModelModel> read(
        retroeng::VirtualFileSystem& files, int record, const std::string& name);
};

}  // namespace skynet::weapons
