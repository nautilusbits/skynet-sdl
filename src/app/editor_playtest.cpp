#include "app/editor_playtest.h"

#include <string>

#include "retroeng/core/log.h"

#include "app/app_format.h"
#include "app/mod_mounts.h"
#include "gameplay/campaign/game_session.h"
#include "ui/devtools/editor_link.h"

namespace skynet::app {

namespace {

using retroeng::Log;

}  // namespace

EditorPlaytest::EditorPlaytest(std::optional<int> port) : port_(port) {}

EditorPlaytest::~EditorPlaytest() = default;

void EditorPlaytest::frame(campaign::GameSession& session, Play play,
                           ModMounts& mods) {
    if (link_ == nullptr) {
        if (!port_) {
            return;
        }
        link_ = std::make_unique<devtools::EditorLinkClient>(*port_);
        Log::info("Edit", "Play-test: linked to the editor on 127.0.0.1:" +
                              std::to_string(*port_));
    }

    if (link_->poll_reloads() == 0) {
        return;
    }

    const std::string map = map_name(session.map_number());
    if (play == Play::none) {
        link_->send(std::string(devtools::EditorLink::failed) +
                    " no map in play");
        return;
    }

    // The mods mounted again (the play-test mod's files changed), then the map
    // entered afresh.
    mods.remount();
    const bool ok = session.reload_map();
    Log::info("Edit", "Play-test: " + map +
                          (ok ? " reloaded from the editor"
                              : " does not reload"));
    link_->send(std::string(ok ? devtools::EditorLink::reloaded
                               : devtools::EditorLink::failed) +
                " " + map);
}

}  // namespace skynet::app
