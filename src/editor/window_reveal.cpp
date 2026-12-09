#include "editor/window_reveal.h"

#include <utility>

#include "retroeng/platform/window.h"
#include "editor/editor_options.h"
#include "editor/editor_window.h"
#include "editor/splash_screen.h"

namespace skynet::editor {
namespace {

// Frames presented hidden (dropped): the first ones are slow (pipelines) and
// lay out the Viewport, its scene comes the next. Shown before the first after
// dropped_frames with the scene, or after reveal_latest without.
constexpr int dropped_frames = 5;
constexpr int reveal_latest = 8;

}  // namespace

WindowReveal::WindowReveal(const EditorOptions& options, EditorWindow& window,
                           std::unique_ptr<SplashScreen> splash)
    : options_(options), window_(window), splash_(std::move(splash)) {}

WindowReveal::~WindowReveal() = default;

void WindowReveal::step(const std::string& status) {
    if (splash_) {
        splash_->step(status);
    }
}

void WindowReveal::show(ViewReady ready) {
    if (window_shown_) {
        return;
    }

    // A hidden or automated run waits for nothing: its frames count (shots,
    // captures).
    const bool waits = !options_.offscreen &&
                       options_.splash_request() != SplashRequest::Automated;
    ++hidden_frames_;
    if (waits &&
        (hidden_frames_ <= dropped_frames ||
         (ready == ViewReady::No && hidden_frames_ <= reveal_latest))) {
        return;
    }

    window_shown_ = true;
    window_.window()->show();
}

void WindowReveal::close_splash() {
    if (window_shown_ && splash_) {
        splash_->close();
    }
}

}  // namespace skynet::editor
