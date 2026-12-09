#include "editor/capture_clock.h"

#include <imgui.h>
#include <imgui_internal.h>

#include "retroeng/core/frame_capture.h"
#include "retroeng/core/log.h"
#include "editor/editor_options.h"

namespace skynet::editor {

CaptureClock::CaptureClock(const EditorOptions& options) : options_(options) {
    if (options_.capture) {
        capture_ = std::make_unique<retroeng::FrameCapture>(
            *options_.capture, options_.capture_fps);
    }
}

CaptureClock::~CaptureClock() = default;

void CaptureClock::frame() {
    if (!capture_) {
        return;
    }

    const std::int64_t ms = capture_->milliseconds();
    shot_ = capture_->take();
    ms_ = ms;
}

void CaptureClock::apply_to_imgui() const {
    if (!capture_) {
        return;
    }

    ImGuiContext* context = ImGui::GetCurrentContext();
    if (context != nullptr) {
        context->Time = static_cast<double>(capture_->seconds());
    }
    ImGuiIO& io = ImGui::GetIO();
    io.DeltaTime = static_cast<float>(capture_->step());
    io.MouseDrawCursor = options_.script.has_value();
}

double CaptureClock::step(double wall) const {
    return capture_ ? capture_->step() : wall;
}

std::optional<float> CaptureClock::seconds() const {
    return capture_ ? std::optional<float>(capture_->seconds()) : std::nullopt;
}

void CaptureClock::report() const {
    if (!capture_) {
        return;
    }
    retroeng::Log::info("Edit",
                        "Capture: " + std::to_string(capture_->taken()) +
                            " frames at " + std::to_string(capture_->fps()) +
                            " fps in " + capture_->dir());
}

}  // namespace skynet::editor
