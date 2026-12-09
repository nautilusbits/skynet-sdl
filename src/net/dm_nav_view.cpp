#include "net/dm_nav_view.h"

#include "net/dm_bots.h"
#include "retroeng/render/renderer.h"
#include "world/navigation/nav_lines.h"

namespace skynet::net {

void DmNavView::capture(DmFrame& frame, const DmBots* bots) {
    frame.nav_outline = nullptr;
    frame.nav_paths.clear();
    const navigation::NavMesh* nav =
        bots != nullptr ? bots->nav() : nullptr;
    if (!shown || nav == nullptr) {
        return;
    }

    // The outline is made once per mesh (the bots' soldier mesh).
    if (outline_for_ != nav) {
        outline_ =
            std::make_shared<const std::vector<retroeng::render::Vertex>>(
                navigation::NavLines::outline(*nav));
        outline_for_ = nav;
    }
    frame.nav_outline = outline_;

    for (const auto& [id, brain] : bots->brains()) {
        (void)id;
        navigation::NavLines::path(brain->body().position, brain->path(),
                                   frame.nav_paths);
    }
}

std::string DmNavView::status(const DmBots* bots) const {
    const char* mesh = bots == nullptr          ? "no bots here"
                       : bots->nav() == nullptr ? "the bots have no mesh"
                                                : "the bots' mesh and paths";
    return std::string("navmesh: ") + (shown ? "on" : "off") + " (" + mesh +
           ")";
}

}  // namespace skynet::net
