#include "editor/editor_arena.h"

#include <vector>

#include "assets/texture_store.h"
#include "formats/game_data.h"
#include "formats/wld_terrain.h"
#include "gameplay/enemies/enemy_models.h"
#include "net/dm_arena.h"
#include "net/dm_avatar_table.h"
#include "render/actors/avatar_renderer.h"
#include "render/level.h"
#include "world/missions/vehicle_mode.h"

namespace skynet::editor {

using missions::VehicleMode;
using retroeng::Vec3;

EditorArena::EditorArena(retroeng::render::Renderer& renderer,
                         formats::GameData& data, Level& level)
    : models_(std::make_unique<enemies::EnemyModels>(&data)),
      textures_(std::make_unique<TextureStore>(&renderer, data)),
      view_(std::make_unique<actors::AvatarRenderer>(renderer, *models_,
                                                     *textures_, level)) {
    stand(level);
}

EditorArena::~EditorArena() = default;

void EditorArena::stand(const Level& level) {
    const formats::WldTerrain* wld = level.wld();
    const net::DmArena arena =
        net::DmArena::from(level.map(), wld, /*map_number=*/0);

    const auto park = [&](VehicleMode kind, const std::vector<Vec3>& spots) {
        for (Vec3 at : spots) {
            if (wld != nullptr) {
                const float floor =
                    static_cast<float>(wld->height_at(at.x, -at.z));
                if (at.y - floor <= drop_reach) {
                    at.y = floor;
                }
            }

            frame_.parked.push_back(net::DmParked{kind, at, 0.0f});
        }
    };
    park(VehicleMode::Jeep, arena.jeep_spots);
    park(VehicleMode::Hk, arena.hk_spots);

    const net::DmAvatarLook look = net::DmAvatarTable::get(spawn_avatar);
    for (const net::DmSpawn& spawn : arena.spawns) {
        net::DmBody body;
        body.position = spawn.feet;
        body.yaw = spawn.yaw;
        body.car_yaw = spawn.yaw;
        body.look = look;
        frame_.bodies.push_back(body);
    }
}

void EditorArena::draw(std::int64_t now_ms) {
    view_->draw(frame_, now_ms);
}

}  // namespace skynet::editor
