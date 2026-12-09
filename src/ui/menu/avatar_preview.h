#pragma once

// Port of SkyNet.Game/Menu/AvatarPreview.cs: the host screen's turning avatar
// (NETMENU1's left box: FUN_00128b3b draws the chosen avatar's idle body and
// head turning through 0x134200 / 0x1348e4; the Godot port's menu.gd did the
// same in a SubViewport): the idle models in the avatar's skin, drawn as the
// arena draws avatars (the game palette, unshaded) into an inset over the
// menu's canvas.
//
// The meshes are built on first use and again when a renderer scope released
// them (a level's end).

#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>

#include "retroeng/core/math.h"
#include "retroeng/render/handles.h"
#include "retroeng/render/rectangle.h"
#include "gameplay/enemies/enemy_models.h"
#include "assets/model_mesh.h"
#include "net/dm_avatar_table.h"
#include "assets/texture_store.h"

namespace retroeng::render {
class Renderer;
}

namespace skynet::formats {
class GameData;
}

namespace skynet::menu {

class AvatarPreview {
public:
    /// Turns per second (radians) and idle frames per second.
    static constexpr float turn_rate = 1.2f;
    static constexpr float idle_rate = 6.0f;

    AvatarPreview(retroeng::render::Renderer& renderer,
                  const formats::GameData& data);

    /// Queues avatar `number` into `area` (canvas units), turned
    /// `seconds` * turn_rate.
    void draw(int number, const retroeng::render::RectF& area, double seconds);

    /// From the feet to the top of the head (its own model, on the body's).
    static float height_of(const enemies::EnemyModelInfo& body,
                           const enemies::EnemyModelInfo* head);

private:
    struct MeshKey {
        std::string file;
        int frame = 0;
        int skin = 0;

        bool operator<(const MeshKey& other) const;
    };

    /// The palette and the textures, made again when a scope released them.
    bool ready();

    void draw_model(const enemies::EnemyModelInfo& model, int frame,
                    const net::DmAvatarLook& look, const retroeng::Mat4& world,
                    std::int64_t now_ms);

    retroeng::render::Renderer& renderer_;
    const formats::GameData& data_;
    enemies::EnemyModels models_;
    std::map<MeshKey, std::optional<ModelMesh>> meshes_;
    std::unique_ptr<TextureStore> textures_;
    retroeng::render::TextureHandle palette_;
};

}  // namespace skynet::menu
