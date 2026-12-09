// Port of SkyNet.Game/LoadProgress.cs: a throttled load count (see
// load_progress.h).

#include "core/load_progress.h"

#include <algorithm>
#include <chrono>
#include <utility>

namespace skynet {

namespace {

std::int64_t steady_ms() {
    using namespace std::chrono;
    return duration_cast<milliseconds>(steady_clock::now().time_since_epoch())
        .count();
}

}  // namespace

LoadProgress::LoadProgress(std::string label, Show show, Clock clock_ms)
    : label_(std::move(label)),
      show_(std::move(show)),
      clock_(clock_ms ? std::move(clock_ms) : Clock(steady_ms)) {}

float LoadProgress::fraction() const {
    if (total_ <= 0) {
        return 0.f;
    }
    return std::clamp(static_cast<float>(done_) / total_, 0.f, 1.f);
}

std::string LoadProgress::text() const {
    if (total_ <= 0) {
        return label_;
    }
    return label_ + " " + std::to_string(done_) + "/" + std::to_string(total_);
}

void LoadProgress::begin(int total) {
    total_ = total;
    done_ = 0;
    shown_at_ = clock_();
}

void LoadProgress::step() {
    ++done_;
    const std::int64_t now = clock_();
    if (now - shown_at_ < interval_ms) {
        return;
    }

    shown_at_ = now;
    if (show_) {
        show_(*this);
    }
}

}  // namespace skynet
