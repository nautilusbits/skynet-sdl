#pragma once

// Port of SkyNet.App/AppHost.Loading.cs: the loading frames. A load blocking
// the loop draws, between its steps, the title art with a line and a bar (or
// the line on the start-up splash while it is up).
//
//   load -> step -> LoadProgress::step -> (100 ms on) draw -> present

#include <functional>
#include <string>

#include "core/load_progress.h"
#include "formats/game_data.h"

namespace retroeng::render {
class Renderer;
}

namespace skynet::menu {
class MenuPainter;
}

namespace skynet::app {

class StartSplash;

/// What a loading frame is drawn with; no painter: no window to draw in yet
/// (the menus' art comes with the game's context).
struct LoadingCanvas {
    menu::MenuPainter* painter = nullptr;
    retroeng::render::Renderer* renderer = nullptr;
    formats::GameKind game = formats::GameKind::None;
};

class LoadingScreen {
public:
    /// Whether a slow level load draws loading frames: hidden while the
    /// session ticks (an exit swaps the map behind the last game frame).
    enum class Show { shown, hidden };

    /// `canvas`: the moment's. `before_frame`: one thread pumps the window,
    /// split drains the frame build.
    LoadingScreen(StartSplash& splash, std::function<LoadingCanvas()> canvas,
                  std::function<void()> before_frame);

    void show(Show show) noexcept { show_ = show; }
    bool hidden() const noexcept { return show_ == Show::hidden; }

    /// A level load slower than this so far shows its next stages (a quick one
    /// never flashes).
    static bool is_long(double elapsed_ms);

    /// A long load's count shown as loading frames.
    LoadProgress progress(const std::string& label);
    /// A level load's stage: on the splash, or a frame once the load is slow.
    void stage(const std::string& status, float fraction, double elapsed_ms);
    /// One loading frame presented (the splash's line while it is up).
    void draw(const std::string& text, float fraction);
    /// A loading frame's canvas queued, not presented.
    void paint(const std::string& text, float fraction);
    /// One frame of the bake's progress ("PREPARING GAME DATA n/N").
    void preparing(int done, int total);
    /// The loading frames since the last line and their cost, into the log.
    void log(const std::string& load);

private:
    StartSplash& splash_;
    std::function<LoadingCanvas()> canvas_;
    std::function<void()> before_frame_;
    Show show_ = Show::shown;
    /// The loading frames drawn since the last log line and their cost.
    int frames_ = 0;
    double ms_ = 0.0;
};

}  // namespace skynet::app
