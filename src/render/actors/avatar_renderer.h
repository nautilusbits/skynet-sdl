#pragma once

// Port of SkyNet.Game/Net/AvatarRenderer.cs: the other players of a deathmatch
// (dm_avatar.gd's meshes): each avatar's body and head (DmAvatar::look(), in
// its DOS avatar's skin as menu::AvatarPreview draws it) at the frame its clip
// shows, both hung off one origin so the head stays on the neck, the feet on
// the reported position, turned by the yaw. Without the avatar models in the
// data, T800RFL with its own clips (the Godot port's first body). One mesh per
// model frame, built on first use; indoors at the shade of the level's light
// where the avatar stands. Build one per level (its meshes live in the level's
// scope).
//
// Step 9: a driver is drawn as the vehicle (SKYNET.EXE's avatar table records
// 13 and 14: NETHUMER.3D with its turret NETHMTRT.3D and barrel NETHMBRL.3D
// turned to the driver's view, NET_HK.3D), the parked ones as DOS parks them
// (0x51F04: NETHUMMT.3D, NET_HKMT.3D), each falling back to the other.
//
// In the enhanced look a model a mod replaces is drawn as its replacement for
// the frame (mods::ReplacedModels), placed as the DOS model is.

#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "retroeng/core/math.h"
#include "retroeng/render/handles.h"
#include "retroeng/render/material.h"
#include "assets/model_mesh.h"
#include "assets/mods/replacement_mesh.h"
#include "net/dm_avatar.h"
#include "net/dm_frame.h"
#include "net/dm_avatar_table.h"
#include "render/actors/dm_nav_lines.h"
#include "net/dm_state.h"
#include "world/missions/vehicle_mode.h"

namespace retroeng::render {
class Renderer;
}

namespace skynet {
class Level;
class LoadProgress;
class TextureStore;
}  // namespace skynet

namespace skynet::enemies {
class EnemyModels;
struct EnemyModelInfo;
}  // namespace skynet::enemies

namespace skynet::actors {

class AvatarRenderer {
public:
    AvatarRenderer(retroeng::render::Renderer& renderer,
                   enemies::EnemyModels& models,
                   skynet::TextureStore& textures,
                   skynet::Level& level);

    skynet::Level& level() const { return *level_; }

    int meshes_built() const {
        return static_cast<int>(meshes_.size());
    }

    /// A mesh to build before play: a model's frame in a skin.
    struct Wanted {
        const enemies::EnemyModelInfo* model = nullptr;
        int frame = 0;
        std::optional<std::pair<int, int>> skin;
    };

    /// Builds now (the map's load) every mesh `looks` can draw (wanted()):
    /// built on first sight, they cost frames of 230 to 930 ms in the first
    /// seconds. A look that joins later is built on sight. Each mesh is a
    /// step of `progress` (may be null).
    void prepare(const std::vector<net::DmAvatarLook>& looks,
                 LoadProgress* progress = nullptr);

    /// Each look's body and head in its skin, each frame; the guns in its
    /// hand (every record), each frame; the fallback body's frames; the
    /// vehicles.
    static std::vector<Wanted> wanted(enemies::EnemyModels& models,
                                      const std::vector<net::DmAvatarLook>& looks);

    /// Queues the avatars and the parked vehicles as `caught` has them.
    void draw(const net::DmFrame& caught, std::int64_t now_ms);

    /// The materials of every mesh built so far, for Renderer::warm_up().
    std::vector<retroeng::render::Material> materials() const;

private:
    /// Console `navmesh on`: the bots' mesh and paths over the level.
    std::unique_ptr<DmNavLines> nav_lines_;
    struct MeshKey {
        std::string file;
        int frame = 0;
        int skin = -1;

        bool operator<(const MeshKey& other) const {
            if (file != other.file) {
                return file < other.file;
            }
            if (frame != other.frame) {
                return frame < other.frame;
            }
            return skin < other.skin;
        }
    };

    /// One vehicle on its wheels or skids at `at`, heading `yaw`; the jeep's
    /// turret and barrel sit on its roof turned `turret` from the bonnet (the
    /// Godot port's dm_vehicle.gd seats them from the bounds: the turret's
    /// underside on the body's top, the barrel at the turret's half height).
    void draw_vehicle(missions::VehicleMode kind, const retroeng::Vec3& at,
                      float yaw, float turret, bool driven,
                      std::int64_t now_ms);

    void draw_model(const enemies::EnemyModelInfo& model, int frame,
                    const std::optional<int>& shade, const retroeng::Mat4& world,
                    std::int64_t now_ms,
                    std::optional<std::pair<int, int>> skin = std::nullopt);

    const ModelMesh* mesh(const enemies::EnemyModelInfo& model, int frame,
                          std::optional<std::pair<int, int>> skin);

    /// One wanted mesh: the mod's replacement in the enhanced look, else the
    /// DOS frame.
    void build(const Wanted& wanted);

    retroeng::render::Renderer& renderer_;
    enemies::EnemyModels& models_;
    skynet::TextureStore& textures_;
    skynet::Level* level_ = nullptr;
    mods::ReplacedModels replaced_;
    std::map<MeshKey, std::optional<ModelMesh>> meshes_;
};

}  // namespace skynet::actors
