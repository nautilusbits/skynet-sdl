#pragma once

// The session's lines on the DOS message window and status queue, and its
// moments (a mission starting, won or lost) handed to the host.

#include <cstdint>
#include <functional>
#include <string>

#include "gameplay/campaign/game_session.h"
#include "ui/hud/dos_hud.h"

namespace skynet::app {

class HudListener final : public campaign::SessionListener {
public:
    hud::DosHud* hud = nullptr;
    std::function<void(const missions::Mission&, const formats::Briefing*,
                       bool restart)>
        started;
    /// auto_restart is off: the app asks RESTART MISSION? (AppHost's
    /// OnRestartOffered).
    std::function<void()> restart;
    /// The host's movie moments (AppHost.Movies.cs WireMovies).
    std::function<void(const missions::Mission&)> completed;
    std::function<void()> campaign_over;

    void mission_complete(const missions::Mission& mission) override {
        if (completed) {
            completed(mission);
        }
    }

    void campaign_complete() override {
        if (campaign_over) {
            campaign_over();
        }
    }

    void mission_started(const missions::Mission& mission,
                         const formats::Briefing* briefing,
                         bool again) override {
        if (started) {
            started(mission, briefing, again);
        }
    }

    void restart_offered(const missions::Mission*) override {
        if (restart) {
            restart();
        }
    }

    void hint(const std::string& text) override {
        if (hud != nullptr) {
            hud->show_hint(text);
        }
    }

    void objective(const std::string& text) override {
        if (hud != nullptr) {
            hud->show_objective(text);
        }
    }

    void status(const std::string& text) override {
        if (hud != nullptr) {
            hud->show_status(text);
        }
    }

    void status(const std::string& text, std::uint8_t colour) override {
        if (hud != nullptr) {
            hud->show_status(text, colour);
        }
    }
};

}  // namespace skynet::app
