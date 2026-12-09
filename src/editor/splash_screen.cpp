#include "editor/splash_screen.h"

#include <chrono>
#include <cstdio>
#include <exception>
#include <string>
#include <utility>

#include "retroeng/core/log.h"
#include "editor/editor_prefs.h"
#include "editor/editor_versions.h"
#include "editor/view_shot.h"

namespace skynet::editor {

SplashScreen::SplashScreen(Present present, Close close)
    : present_(std::move(present)),
      close_(std::move(close)),
      clock_(std::chrono::steady_clock::now()) {}

bool SplashScreen::shows(SplashRequest request, const EditorPrefs& prefs) {
    switch (request) {
        case SplashRequest::Forced:
            return true;
        case SplashRequest::Automated:
            return false;
        case SplashRequest::Normal:
        default:
            return prefs.show_splash;
    }
}

std::string SplashScreen::version(formats::GameKind game) {
    return "v" + EditorVersions::editor() + " (" + EditorVersions::build_date() +
           ") - RetroEng " + EditorVersions::engine() +
           (game == formats::GameKind::FutureShock ? " - Future Shock" : "");
}

void SplashScreen::save_shot(
    const std::string& path,
    const std::optional<retroeng::platform::SplashImage>& art) {
    if (!art) {
        retroeng::Log::warn(
            "Edit", "Splash: no title art in the data, no picture saved");
        return;
    }

    try {
        view_shot::write_bmp(path, art->width, art->height, art->rgba);
    } catch (const std::exception& e) {
        retroeng::Log::warn("Edit", "Splash: " + path + ": " + e.what());
        return;
    }
    retroeng::Log::info("Edit", "Splash: picture saved to " + path);
}

std::string SplashScreen::mission(int number, formats::GameKind game) {
    return std::string("Opening ") +
           (game == formats::GameKind::FutureShock ? "Future Shock " : "") +
           "mission " + std::to_string(number) + "...";
}

std::string SplashScreen::arena(int number) {
    char text[64];
    std::snprintf(text, sizeof(text), "Opening arena MAP.%03d...", number);
    return text;
}

void SplashScreen::step(const std::string& status) {
    if (!open_) {
        return;
    }

    status_ = status;
    shown_.push_back(status);
    retroeng::Log::info("Edit", "Splash: " + status);
    present_(status);
}

void SplashScreen::close() {
    if (!open_) {
        return;
    }

    open_ = false;
    if (close_) {
        close_();
    }
    const double ms = std::chrono::duration<double, std::milli>(
                          std::chrono::steady_clock::now() - clock_)
                          .count();
    char line[64];
    std::snprintf(line, sizeof(line), "Splash: closed after %.0f ms", ms);
    retroeng::Log::info("Edit", line);
}

}  // namespace skynet::editor
