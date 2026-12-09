#pragma once

// A deathmatch's avatar drawer and its textures (the level's scope, the game's
// models): made at the map's load, freed only after change_world, so the frame
// build never sees it go.

#include <cstdint>
#include <memory>
#include <vector>

namespace retroeng::render {
class Renderer;
struct Material;
}  // namespace retroeng::render
namespace skynet {
class Level;
class LoadProgress;
class TextureStore;
}  // namespace skynet
namespace skynet::actors {
class AvatarRenderer;
}
namespace skynet::formats {
class GameData;
}
namespace skynet::net {
class DmFrame;
class DmGame;
}  // namespace skynet::net

namespace skynet::app {

class AvatarDrawer {
public:
    AvatarDrawer();
    ~AvatarDrawer();

    /// The map's drawer, made once per map, and the arena's avatar meshes,
    /// all built at the load; their materials.
    std::vector<retroeng::render::Material> prepare(
        retroeng::render::Renderer& renderer, const formats::GameData& data,
        net::DmGame& dm, Level& level, LoadProgress& progress);
    /// The other players and parked vehicles (nothing before prepare).
    void draw(const net::DmFrame& bodies, std::int64_t animation_ms);
    void free();

private:
    std::unique_ptr<TextureStore> textures_;
    std::unique_ptr<actors::AvatarRenderer> view_;
};

}  // namespace skynet::app
