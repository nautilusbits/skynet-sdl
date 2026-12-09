#include "editor/editor_robots.h"

#include <cstdint>
#include <memory>

#include "data/game_tables.h"
#include "formats/game_data.h"
#include "gameplay/enemies/enemy.h"
#include "gameplay/enemies/enemy_models.h"
#include "render/actors/enemy_renderer.h"
#include "gameplay/enemies/robots.h"
#include "render/level.h"
#include "assets/texture_store.h"

namespace skynet::editor {

EditorRobots::EditorRobots(retroeng::render::Renderer& renderer,
                           formats::GameData& data,
                           const Level& level)
    : collision_(LevelCollision::from_block(level.block(), level.map(),
                                                  level.wld())),
      models_(std::make_unique<enemies::EnemyModels>(&data)),
      textures_(std::make_unique<TextureStore>(&renderer, data)),
      robots_(std::make_unique<enemies::Robots>(
          *data::GameTables::ais(), *models_, *collision_.world)),
      view_(std::make_unique<actors::EnemyRenderer>(
          renderer, *textures_, level.palette(), &level)) {
    robots_->populate(level.map());
    for (const std::unique_ptr<enemies::Enemy>& robot :
         robots_->all()) {
        robot->settle();
        robot->update_transforms();
    }
}

EditorRobots::~EditorRobots() = default;

void EditorRobots::draw(std::int64_t now_ms) {
    view_->draw(*robots_, now_ms);
}

}  // namespace skynet::editor
