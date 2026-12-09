#pragma once

// Port of SkyNet.Game/LoadProgress.cs: a long load's count, handed to `show`
// (a loading frame) at most once per interval_ms: a frame costs a present, and
// a load quicker than one interval shows nothing (no flash).
//
//   LoadProgress p("PREPARING PLAYER MODELS", draw);
//   p.begin(1188);
//   for (...) { build(...); p.step(); }   // draw(p) every 100 ms: "... 412/1188"

#include <cstdint>
#include <functional>
#include <string>

namespace skynet {

class LoadProgress {
public:
    using Show = std::function<void(const LoadProgress&)>;
    using Clock = std::function<std::int64_t()>;

    /// The time between two frames shown (ms): 10 a second (a frame costs
    /// ~7 ms: 7 % of the load).
    static constexpr int interval_ms = 100;

    /// `clock_ms` defaults to the steady clock's milliseconds.
    LoadProgress(std::string label, Show show, Clock clock_ms = nullptr);

    /// The steps done.
    int done() const { return done_; }

    /// The steps of the load; 0 before begin().
    int total() const { return total_; }

    /// Done of total, 0 to 1.
    float fraction() const;

    /// The status line: "LABEL 412/1188".
    std::string text() const;

    /// The load starts with `total` steps (the first frame one interval on).
    void begin(int total);

    /// One step done; shown when an interval passed since the last frame.
    void step();

private:
    std::string label_;
    Show show_;
    Clock clock_;
    std::int64_t shown_at_ = 0;
    int done_ = 0;
    int total_ = 0;
};

}  // namespace skynet
