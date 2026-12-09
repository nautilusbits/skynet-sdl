#pragma once

// Port of SkyNet.Game/Vehicles/CockpitRenderer.cs: the vehicle as DOS's player
// sees it from inside - its own .3D (HUMMER.3D, HKCOCKPT.3D; HUD table
// 0x44700) at VehicleController::cockpit_world(). Back faces are culled, so
// from inside only the windscreen frame, the roll bar and the bonnet show;
// drawn flat and out of the fog, as DOS draws it (the Godot port's
// _attach_cockpit, unshaded). PANEL1/PANEL2.IMG are never loaded by the
// executable: the panel stays PANEL0.
//
// In the enhanced look a mod's replacement of the cockpit model
// (ReplacedModels, frame 0) is drawn instead, lit as the world. Both meshes
// are built when the cockpit's DOS model is first read (the game context does it before any level's renderer
// scope), so a map change never releases them.

#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <vector>

#include "retroeng/render/handles.h"
#include "retroeng/render/material.h"
#include "assets/model_mesh.h"
#include "assets/mods/replacement_mesh.h"
#include "assets/texture_store.h"
#include "world/missions/vehicle_mode.h"

namespace retroeng::render {
class Renderer;
}
namespace skynet::formats {
class GameData;
class Model3D;
}
namespace skynet::vehicles {
class VehicleController;
}

namespace skynet::actors {

class CockpitRenderer {
public:
    /// `kept`: the mods' surfaces kept across maps; null: made in the map's
    /// scope.
    CockpitRenderer(retroeng::render::Renderer& renderer,
                    formats::GameData& data,
                    retroeng::render::TextureHandle palette,
                    mods::KeptSurfaces* kept = nullptr);

    CockpitRenderer(const CockpitRenderer&) = delete;
    CockpitRenderer& operator=(const CockpitRenderer&) = delete;

    /// The cockpit mesh of a mode, built on first use; null when the model is
    /// missing.
    const ModelMesh* mesh(missions::VehicleMode mode);

    /// The materials of both cockpits, for the renderer's warm-up.
    std::vector<Material> materials();

    /// Queues the cockpit of `vehicle` for this frame (nothing on foot);
    /// `enhanced`: the enhanced look, where a mod's replacement stands in.
    void draw(const vehicles::VehicleController& vehicle, float alpha,
              std::int64_t now_ms, bool enhanced = false);

    /// Queues the cockpit of a `mode` vehicle placed by `world`
    /// (VehicleController::cockpit_world(), caught by the simulation).
    void draw(missions::VehicleMode mode, const retroeng::Mat4& world,
              std::int64_t now_ms, bool enhanced = false);

private:
    static Material flat(const ModelMesh::Part& part);

    retroeng::render::Renderer& renderer_;
    formats::GameData& data_;
    retroeng::render::TextureHandle palette_;
    TextureStore textures_;
    TextureStore replaced_textures_;
    mods::ReplacedModels replaced_;
    std::map<missions::VehicleMode, std::optional<ModelMesh>> meshes_;
    std::map<missions::VehicleMode, std::unique_ptr<formats::Model3D>> models_;
};

}  // namespace skynet::actors
