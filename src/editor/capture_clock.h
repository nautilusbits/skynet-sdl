#pragma once

// --capture: the frames saved and the clock they drive instead of the wall
// clock.

#include <cstdint>
#include <memory>
#include <optional>
#include <string>

namespace retroeng {
class FrameCapture;
}

namespace skynet::editor {

struct EditorOptions;

class CaptureClock {
public:
    explicit CaptureClock(const EditorOptions& options);
    ~CaptureClock();

    /// This frame's file and the levels' animation clock.
    void frame();

    /// ImGui on the capture's clock, its pointer drawn in a scripted run.
    void apply_to_imgui() const;

    /// The frame's time step, seconds; `wall` without a capture.
    double step(double wall) const;
    /// The capture's time, seconds; null: no capture.
    std::optional<float> seconds() const;
    /// The clock (ms) the levels' records play at; nullopt: their own.
    const std::optional<std::int64_t>& ms() const { return ms_; }
    /// The frame's file; null: none.
    const std::optional<std::string>& shot() const { return shot_; }

    /// The summary line, at the loop's end.
    void report() const;

private:
    const EditorOptions& options_;
    std::unique_ptr<retroeng::FrameCapture> capture_;
    std::optional<std::string> shot_;
    std::optional<std::int64_t> ms_;
};

}  // namespace skynet::editor
