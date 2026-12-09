#include "app/loading_screen.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <optional>
#include <utility>
#include <vector>

#include "retroeng/core/log.h"
#include "retroeng/core/math.h"
#include "retroeng/render/rectangle.h"
#include "retroeng/render/renderer.h"

#include "app/app_format.h"
#include "app/start_splash.h"
#include "ui/menu/menu_painter.h"

namespace skynet::app {

namespace {

using retroeng::Log;

/// A level load slower than this so far shows its next stages (a quick one
/// never flashes).
constexpr double long_load_ms = 250.0;

// The loading frame's band, line and bar on the DOS 320 x 200 screen.
constexpr retroeng::render::Rect loading_band{0, 166, 320, 34};
constexpr retroeng::render::Rect loading_line{8, 168, 304, 14};
constexpr retroeng::render::Rect loading_bar{16, 186, 288, 6};
constexpr retroeng::Vec4 loading_shade{0.0f, 0.0f, 0.0f, 0.75f};
constexpr retroeng::Vec4 loading_clear{0.0f, 0.0f, 0.0f, 1.0f};

}  // namespace

LoadingScreen::LoadingScreen(StartSplash& splash,
                             std::function<LoadingCanvas()> canvas,
                             std::function<void()> before_frame)
    : splash_(splash),
      canvas_(std::move(canvas)),
      before_frame_(std::move(before_frame)) {}

bool LoadingScreen::is_long(double elapsed_ms) {
    return elapsed_ms >= long_load_ms;
}

void LoadingScreen::preparing(int done, int total) {
    // Behind the splash the window is hidden: the count goes on the splash.
    if (splash_.is_up()) {
        splash_.count("Preparing game data " + std::to_string(done) + "/" +
                      std::to_string(total));
        return;
    }
    draw("PREPARING GAME DATA " + std::to_string(done) + "/" +
             std::to_string(total),
         static_cast<float>(done) / static_cast<float>(std::max(total, 1)));
}

LoadProgress LoadingScreen::progress(const std::string& label) {
    return LoadProgress(label, [this](const LoadProgress& p) {
        draw(p.text(), p.fraction());
    });
}

void LoadingScreen::stage(const std::string& status, float fraction,
                            double elapsed_ms) {
    if (splash_.is_up()) {
        splash_.status(status);
        return;
    }
    if (hidden() || !is_long(elapsed_ms)) {
        return;
    }

    std::string upper = status;
    for (char& c : upper) {
        c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    }
    draw(upper, fraction);
}

void LoadingScreen::draw(const std::string& text, float fraction) {
    if (splash_.is_up()) {
        splash_.line(text);
        return;
    }
    // No window to draw in yet (the menus' art comes with the context).
    const LoadingCanvas canvas = canvas_();
    if (canvas.painter == nullptr || canvas.renderer == nullptr) {
        return;
    }

    const std::chrono::steady_clock::time_point started =
        std::chrono::steady_clock::now();
    before_frame_();

    paint(text, fraction);
    canvas.renderer->present_no_scene(loading_clear);
    frames_++;
    ms_ += ms_since(started);
}

void LoadingScreen::paint(const std::string& text, float fraction) {
    using menu::MenuLayout;
    using menu::MenuPainter;
    const LoadingCanvas canvas = canvas_();
    MenuPainter& painter = *canvas.painter;
    painter.use(std::nullopt);
    painter.fill_window(MenuPainter::black);

    // Future Shock shows its own art; SkyNET (or FS data without it) the
    // SkyNET title.
    const std::vector<menu::ImagePatch> patches(
        MenuLayout::shock_loading_patches.begin(),
        MenuLayout::shock_loading_patches.end());
    const bool shock_art =
        canvas.game == formats::GameKind::FutureShock &&
        painter.own_image(MenuLayout::shock_loading_image,
                          MenuLayout::shock_loading_palette, 0, 0, patches);
    if (!shock_art) {
        painter.image(MenuLayout::title_image, MenuLayout::title_palette, 0, 0);
    }
    painter.fill(loading_band, loading_shade);
    painter.text_in(MenuLayout::net_font, text, loading_line,
                    MenuPainter::text_green);
    painter.outline(loading_bar, MenuPainter::text_green);

    // An empty bar draws nothing: the engine fills the whole window for a
    // zero-width rectangle.
    const int filled = static_cast<int>(
        static_cast<float>(loading_bar.width) * std::clamp(fraction, 0.0f, 1.0f));
    if (filled > 0) {
        retroeng::render::Rect bar = loading_bar;
        bar.width = filled;
        painter.fill(bar, MenuPainter::text_green);
    }
}

void LoadingScreen::log(const std::string& load) {
    if (frames_ == 0) {
        return;
    }
    Log::info("App", load + ": " + std::to_string(frames_) +
                         " loading frames, " + whole(ms_) + " ms");
    frames_ = 0;
    ms_ = 0.0;
}

}  // namespace skynet::app
