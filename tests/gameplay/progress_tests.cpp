// Ports SkyNet.Game.Tests/LoadProgressTests.cs: a long load's throttled count.

#include "support/test_support.h"

#include <cstdint>
#include <string>
#include <vector>

#include "core/load_progress.h"

namespace skynet_tests {
namespace {

using skynet::LoadProgress;

void quick_load_shows_nothing() {
    std::int64_t now = 0;
    int shown = 0;
    LoadProgress p("MODELS", [&shown](const LoadProgress&) { ++shown; },
                   [&now] { return now; });
    // Done within one interval: no frame.
    const int steps = LoadProgress::interval_ms - 1;
    p.begin(steps);
    for (int i = 0; i < steps; ++i) {
        ++now;
        p.step();
    }

    CHECK_EQ(0, shown);
    CHECK_EQ(steps, p.done());
}

void shows_once_per_interval() {
    std::int64_t now = 0;
    std::vector<int> shown;
    LoadProgress p("MODELS",
                   [&shown](const LoadProgress& q) { shown.push_back(q.done()); },
                   [&now] { return now; });
    p.begin(1000);
    // 10 ms a step: 1000 steps over 10 s.
    for (int i = 0; i < 1000; ++i) {
        now += 10;
        p.step();
    }

    // A frame every `every` steps: the first interval's end rounded up.
    const int every = (LoadProgress::interval_ms + 9) / 10;
    CHECK_EQ(static_cast<std::size_t>(1000 / every), shown.size());
    if (shown.size() < 2) {
        return;
    }
    CHECK_EQ(every, shown[0]);
    CHECK_EQ(2 * every, shown[1]);
}

void text_and_fraction() {
    std::int64_t now = 0;
    const LoadProgress* seen = nullptr;
    LoadProgress p("PREPARING THE PLAYERS' MODELS",
                   [&seen](const LoadProgress& q) { seen = &q; },
                   [&now] { return now; });
    CHECK_EQ(0.f, p.fraction());
    CHECK_EQ(std::string("PREPARING THE PLAYERS' MODELS"), p.text());
    p.begin(4);
    now = LoadProgress::interval_ms;
    p.step();

    CHECK(seen == &p);
    CHECK_EQ(std::string("PREPARING THE PLAYERS' MODELS 1/4"), p.text());
    CHECK_EQ(0.25f, p.fraction());
}

}  // namespace

TEST_SUITE("progress") {

TEST_CASE("progress: quick load shows nothing") {
    quick_load_shows_nothing();
}

TEST_CASE("progress: shows once per interval") {
    shows_once_per_interval();
}

TEST_CASE("progress: text and fraction") {
    text_and_fraction();
}

}  // TEST_SUITE

}  // namespace skynet_tests
