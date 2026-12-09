#pragma once

// Port of SkyNet.Edit/EditorRobots.cs: the shown level's robots, placed and
// drawn by the game's own code: Robots::populate stands each on its floor,
// Enemy::settle does the first tick's walker snap, EnemyRenderer draws them.
// Never ticked: they stay as the game shows them on entering the map.
//
//   MAP + block -> collision world -> Robots::populate -> settle ->
//   EnemyRenderer::draw (each frame)
//
// The level is loaded with static_robots=false: the bake's robots stand at
// their markers.

#include <cstdint>
#include <memory>

#include "world/collision/level_collision.h"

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
class Robots;
}  // namespace skynet::enemies

namespace skynet::actors {
class EnemyRenderer;
}  // namespace skynet::actors

namespace skynet::editor {

class EditorRobots {
public:
    /// The robots of `level`, drawn into `renderer` (the level must outlive
    /// this).
    EditorRobots(retroeng::render::Renderer& renderer, formats::GameData& data,
                 const Level& level);
    ~EditorRobots();

    EditorRobots(const EditorRobots&) = delete;
    EditorRobots& operator=(const EditorRobots&) = delete;

    const enemies::Robots& robots() const { return *robots_; }

    void draw(std::int64_t now_ms);

private:
    // The world the robots stand in; declared before them so it outlives
    // them.
    LevelCollisionWorld collision_;
    std::unique_ptr<enemies::EnemyModels> models_;
    std::unique_ptr<TextureStore> textures_;
    std::unique_ptr<enemies::Robots> robots_;
    std::unique_ptr<actors::EnemyRenderer> view_;
};

}  // namespace skynet::editor
