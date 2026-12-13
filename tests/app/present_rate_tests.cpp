// The FPS readout counts presented frames, and the split loop's simulation
// waits for main's presents (present_rate.h, present_pacer.h).

#include <atomic>
#include <chrono>
#include <stdexcept>
#include <thread>

#include "app/present_pacer.h"
#include "app/present_rate.h"
#include "app/start_splash.h"
#include "retroeng/platform/window.h"
#include "support/test_support.h"

namespace skynet_tests {
namespace {

using skynet::app::PresentPacer;
using skynet::app::PresentRate;
using Clock = PresentRate::Clock;
using std::chrono::microseconds;

/// The split loop's simulation pumps every 0.5 ms (2000 a second).
constexpr microseconds pump_step{500};
/// A 60 Hz display.
constexpr microseconds refresh{16667};

/// A fake host: pumps every pump_step from `start` for `length`; main
/// presents once every `present_every` (zero: once a pump).
Clock::time_point run(PresentRate& rate, Clock::time_point start,
                      microseconds length, microseconds present_every,
                      int& presented) {
    Clock::time_point next_present = start + present_every;
    for (microseconds t{0}; t < length; t += pump_step) {
        const Clock::time_point now = start + t;
        if (present_every.count() == 0) {
            ++presented;
        }
        while (present_every.count() > 0 && now >= next_present) {
            ++presented;
            next_present += present_every;
        }
        rate.pump(now, presented);
    }
    return start + length;
}

}  // namespace

TEST_SUITE("present_rate") {

TEST_CASE("present_rate: counts presented frames, not pumps") {
    PresentRate rate;
    int presented = 0;
    run(rate, Clock::time_point{} + std::chrono::seconds(1),
        microseconds(2000000), refresh, presented);
    CHECK(rate.summary().fps > 57.0f);
    CHECK(rate.summary().fps < 63.0f);
}

TEST_CASE("present_rate: a VSync switch does not inflate it") {
    // VSync off on a desktop (every pump presented), the switch's stall
    // (the swapchain remade, nothing presented), then the display's 60 Hz.
    PresentRate rate;
    int presented = 0;
    Clock::time_point t = run(rate, Clock::time_point{} + std::chrono::seconds(1),
                              microseconds(1000000), microseconds(0), presented);
    CHECK(rate.summary().fps > 1900.0f);
    t += std::chrono::milliseconds(150);
    rate.pump(t, presented);
    run(rate, t, microseconds(1500000), refresh, presented);
    CHECK(rate.summary().fps > 57.0f);
    CHECK(rate.summary().fps < 63.0f);
}

TEST_CASE("present_rate: the simulation waits for main's presents") {
    PresentPacer pacer;
    std::atomic<bool> done{false};
    std::atomic<int> taken{0};
    int submitted = 0;
    std::thread simulation([&] {
        while (!done.load()) {
            pacer.wait(std::chrono::milliseconds(100));
            pacer.submitted();
            ++submitted;
        }
    });

    // Main takes a frame every 2 ms, 50 times.
    for (int i = 0; i < 50; ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
        pacer.taken();
        ++taken;
    }
    done.store(true);
    pacer.taken();
    simulation.join();
    // One submit ahead of the takes at most, and one after the last.
    CHECK(submitted <= taken.load() + 2);
}

TEST_CASE("present_rate: only main steps the splash") {
    // Closing the splash pumps SDL's events, which SDL allows on main only:
    // the split loop's simulation stepping it froze 2.0.3's intro behind
    // SDL's assertion box.
#ifdef NDEBUG
    return;
#endif

    skynet::app::StartSplash splash;
    retroeng::platform::Window window;
    bool refused = false;
    std::thread simulation([&] {
        try {
            splash.presented(window);
        } catch (const std::exception&) {
            refused = true;
        }
    });
    simulation.join();
    CHECK(refused);
    CHECK_NOTHROW(splash.presented(window));
}

TEST_CASE("present_rate: a load's lines reach the splash on main") {
    // A level loading on the simulation may report its stages: the lines
    // wait for main's next step instead of drawing (and pumping) there.
    skynet::app::StartSplash splash;
    retroeng::platform::Window window;
    bool failed = false;
    std::thread simulation([&] {
        try {
            splash.status("Loading the mission...");
            splash.count("Preparing game data 1/2");
        } catch (const std::exception&) {
            failed = true;
        }
    });
    simulation.join();
    CHECK_FALSE(failed);
    CHECK(splash.shown().empty());

    splash.presented(window);
    CHECK(splash.shown() == "Preparing game data 1/2");

    // On main a line shows at once (the loads before the loop).
    splash.line("Checking the game data...");
    CHECK(splash.shown() == "Checking the game data...");
}

}  // TEST_SUITE
}  // namespace skynet_tests
