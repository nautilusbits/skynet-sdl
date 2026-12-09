#include "app/avatar_drawer.h"

#include "assets/texture_store.h"
#include "core/load_progress.h"
#include "formats/game_data.h"
#include "net/dm_game.h"
#include "render/actors/avatar_renderer.h"
#include "render/level.h"

namespace skynet::app {

AvatarDrawer::AvatarDrawer() = default;
AvatarDrawer::~AvatarDrawer() = default;

std::vector<retroeng::render::Material> AvatarDrawer::prepare(
    retroeng::render::Renderer& renderer, const formats::GameData& data,
    net::DmGame& dm, Level& level, LoadProgress& progress) {
    if (!view_) {
        textures_ = std::make_unique<TextureStore>(&renderer, data);
        view_ = std::make_unique<actors::AvatarRenderer>(
            renderer, dm.models(), *textures_, level);
    }
    view_->prepare(dm.looks(), &progress);
    return view_->materials();
}

void AvatarDrawer::draw(const net::DmFrame& bodies,
                        std::int64_t animation_ms) {
    if (view_) {
        view_->draw(bodies, animation_ms);
    }
}

void AvatarDrawer::free() {
    view_.reset();
    textures_.reset();
}

}  // namespace skynet::app
