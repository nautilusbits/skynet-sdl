#pragma once

// The shown level's deathmatch markers as the game draws what stands on them
// (View > Markers): a parked jeep on every marker 101, a parked HK on every
// 102, a player on every spawn, turned as he spawns. Read by the game's own
// code, drawn by its AvatarRenderer; nothing ticks.
//
//   MAP -> DmArena::from -> DmFrame (parked, bodies) ->
//   AvatarRenderer::draw (each frame)

#include <cstdint>
#include <memory>

#include "net/dm_frame.h"

namespace retroeng::render {
class Renderer;
}

namespace skynet::formats {
class GameData;
}

namespace skynet {
class Level;
class TextureStore;
}  // namespace skynet

namespace skynet::enemies {
class EnemyModels;
}  // namespace skynet::enemies

namespace skynet::actors {
class AvatarRenderer;
}  // namespace skynet::actors

namespace skynet::editor {

class EditorArena {
public:
    /// The markers of `level`, drawn into `renderer` (the level must outlive
    /// this).
    EditorArena(retroeng::render::Renderer& renderer, formats::GameData& data,
                Level& level);
    ~EditorArena();

    EditorArena(const EditorArena&) = delete;
    EditorArena& operator=(const EditorArena&) = delete;

    void draw(std::int64_t now_ms);

private:
    /// The avatar standing on the spawns (DmAvatarTable: SOLDIER 1).
    static constexpr int spawn_avatar = 1;
    /// A vehicle marker this close above the ground parks on it, as the host
    /// drops it; higher ones (a roof) stay at the marker.
    static constexpr float drop_reach = 64.0f;

    void stand(const Level& level);

    std::unique_ptr<enemies::EnemyModels> models_;
    std::unique_ptr<TextureStore> textures_;
    std::unique_ptr<actors::AvatarRenderer> view_;
    net::DmFrame frame_;
};

}  // namespace skynet::editor
