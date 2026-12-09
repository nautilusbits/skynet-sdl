#include "app/start_splash.h"

#include "retroeng/core/log.h"
#include "retroeng/core/log_header.h"
#include "retroeng/platform/splash_window.h"
#include "retroeng/platform/window.h"

#include "formats/game_data.h"
#include "ui/menu/title_art.h"

namespace skynet::app {

namespace {

using retroeng::Log;
using retroeng::platform::Window;

/// The date of the built commit (cmake/build_date.cmake), as "2026-10-26".
std::string build_date_iso() { return SKYNET_BUILD_DATE; }

/// "v1.1.0 (2026-10-26) - RetroEng 0.33.1".
std::string build_version_line() {
#ifdef SKYNET_VERSION
    const std::string version = SKYNET_VERSION;
#else
    const std::string version = "0.0.0";
#endif
    return "v" + version + " (" + build_date_iso() + ") - RetroEng " +
           std::string(retroeng::LogHeader::engine_version());
}

}  // namespace

StartSplash::StartSplash() = default;
StartSplash::~StartSplash() = default;

void StartSplash::open(formats::GameData& data, Window& window) {
    splash_ = std::make_unique<retroeng::platform::SplashWindow>(
        menu::TitleArt::splash(data), "SkyNET", build_version_line());
    if (!splash_->is_open()) {
        // No splash (no display): the window shows itself.
        splash_.reset();
        window_revealed_ = true;
        window.show();
        return;
    }

    status("Starting the renderer...");
}

void StartSplash::status(const std::string& status) {
    if (!splash_) {
        return;
    }

    splash_->set_status(status);
    Log::info("App", "Splash: " + status);
}

void StartSplash::line(const std::string& text) {
    if (splash_) {
        splash_->set_status(text);
    }
}

void StartSplash::count(const std::string& text) {
    if (!splash_) {
        return;
    }

    splash_->set_status(text);
    splash_->pump();
}

void StartSplash::presented(Window& window) {
    if (!splash_) {
        return;
    }

    if (window_revealed_) {
        // The splash goes once the window shows a presented frame, not an
        // invisible one: a Deferred window is transparent for its first frames.
        if (!window.is_revealed()) {
            return;
        }

        splash_->close();
        splash_.reset();
        Log::info("App", "Splash: closed");
        return;
    }

    // Showing it before the first, slow present left it blank white: wait for
    // eight frames.
    if (++hidden_frames_ >= 8) {
        window_revealed_ = true;
        window.show();
    }
}

}  // namespace skynet::app
