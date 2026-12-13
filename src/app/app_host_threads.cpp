// The loop's threads (AppHost.Threads.cs).
// --threads, docs/plans/engine-threads.md T6, B1 and decision 1. Single:
// today's loop, all on main. Split: three threads, the modes unchanged.
//
//   main        SDL events -> queue      window requests <- queue
//               present the built frames
//   simulation  pump_events(queue) -> menus, console, pump -> FixedLoop ticks
//               -> capture(snapshot) --+
//   frame build build_frame(snapshot) -> packet <--+--> main
//
// The simulation hands each frame's snapshot over and runs the next ticks
// while it is drawn; a frame with the menus or the console up is drawn while
// it waits (they are read live). Before it changes what the build reads by
// reference (a level, the look, the game) it waits for the frames in flight
// (change_world), so ticks run in the single thread's order and demos
// replay as on one thread.

#include "app/app_host.h"

#include <atomic>
#include <cstdio>
#include <exception>
#include <thread>

#include "retroeng/core/log.h"
#include "retroeng/core/loop.h"
#include "retroeng/core/thread_stack.h"
#include "retroeng/platform/window.h"
#include "retroeng/render/renderer.h"

#include "app/app_format.h"
#include "gameplay/campaign/game_session.h"
#include "gameplay/player/player_controller.h"
#include "ui/menu/menu_system.h"

namespace skynet::app {

namespace {

using retroeng::Log;

}  // namespace

void AppHost::change_world(WorldChange what) {
    // A level load, the look, the game: the simulation waits until no frame is
    // being drawn, then moves the phase's epoch, before it changes what a
    // frame build reads by reference.
    world_gate_.change(what);
}

// The frame every mode draws: the map (when one is shown and no full-screen
// menu hides it) with the robots, the weapon, the cockpit and the HUD, then the
// menus, the developer displays and the console, presented. The simulation
// catches what the frame needs (capture_frame) and the frame build draws it
// (build_frame): at once on one thread, or on the frame-build thread while the
// simulation goes on (a frame with menus or the console up waits: they are
// drawn live).
void AppHost::draw_frame(float alpha) {
    const std::chrono::steady_clock::time_point started =
        std::chrono::steady_clock::now();
    if (frame_build_ == nullptr) {
        capture_frame(solo_frame_, alpha);
        build_frame(solo_frame_);
        // Offscreen has no swapchain to show on: every built frame counts.
        if (renderer_->presented() || options_.offscreen) {
            ++presented_;
        }
        log_perf(ms_since(started));
        return;
    }

    capture_alpha_ = alpha;
    if (!capture_call_) {
        capture_call_ = [this](FrameSnapshot& s) {
            capture_frame(s, capture_alpha_);
        };
    }
    // A frame with the menus or the console up is drawn while the simulation
    // waits: the build reads them live.
    frame_build_->submit(capture_call_, live_ui()
                                             ? retroeng::FrameSync::Wait
                                             : retroeng::FrameSync::Overlap);
    pacer_.submitted();
    // Split: the capture and the hand-over (the build runs on its thread).
    log_perf(ms_since(started));
}

void AppHost::log_perf(double build_ms) {
    // In play only.
    if (level_ == nullptr || (menu_ != nullptr && menu_->pauses_game())) {
        frame_times_.drop_ticks();
        return;
    }

    const retroeng::render::RenderStats stats = renderer_->stats();
    retroeng::devtools::FrameCounts counts;
    counts.build_ms = build_ms;
    counts.draw_calls = stats.draw_calls;
    counts.triangles = stats.triangles;
    counts.gpu_wait_ms = stats.gpu_wait;
    if (const std::optional<std::string> line = frame_times_.play_frame(
            counts, seconds_since(started_), session().player().position)) {
        Log::info("Perf", *line);
    }
}

void AppHost::run_loop(retroeng::FixedLoop& loop) {
    if (frame_build_ == nullptr) {
        loop.run(*this);
        return;
    }

    // AppHost.Threads.cs's RunLoop: main pumps the events and presents the
    // built frames while the simulation ticks and the frame build draws.
    std::exception_ptr failure;
    std::atomic<int> running{1};
    retroeng::ThreadGuard::take_turn();
    window_.set_events(retroeng::platform::EventSource::Queue);
    renderer_->start_building();
    std::thread simulation([&] {
        // Stack for a stack overflow's crash report.
        retroeng::keep_crash_stack();
        try {
            retroeng::ThreadGuard::take_turn();
            loop.run(*this);
            frame_build_->drain();
        } catch (...) {
            failure = std::current_exception();
            // The frames in flight still need main to present them before the
            // build can stop.
            try {
                frame_build_->drain();
            } catch (...) {
                // The first failure is the one reported.
            }
        }
        running.store(0);
    });

    // Main: the events, the window requests and the frames, until the
    // simulation ends.
    while (running.load() == 1) {
        window_.queue_events();
        window_.run_requests();
        if (!renderer_->present_built(1)) {
            continue;
        }
        pacer_.taken();
        // Closing the splash pumps SDL's events: main only.
        splash_.presented(window_);
        // As the single thread counts: a frame that reached the screen (or,
        // offscreen, its target).
        if (renderer_->presented() || options_.offscreen) {
            ++presented_;
        }
    }

    simulation.join();
    window_.run_requests();

    // The last frame published (a --screenshot's) is shown before the threads
    // stop.
    while (renderer_->present_built(0)) {
        ++presented_;
    }

    const double wait_us = frame_build_->wait_ms() * 1000.0;
    const int built = frame_build_->frames();
    frame_build_.reset();
    capture_call_ = nullptr;
    renderer_->stop_building();
    window_.set_events(retroeng::platform::EventSource::Sdl);
    retroeng::ThreadGuard::take_turn();
    char line[192];
    std::snprintf(line, sizeof line,
                  "Threads: split; the simulation waited %.1f us a frame for "
                  "the frame build (%d frames)",
                  wait_us, built);
    std::string text(line);
    if (const std::size_t dot = text.find(".0 us"); dot != std::string::npos) {
        text.erase(dot + 1, 2);
    }
    Log::info("App", text);
    if (failure) {
        std::rethrow_exception(failure);
    }
}

}  // namespace skynet::app
