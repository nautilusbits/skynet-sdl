#pragma once
// Port of SkyNet.Game/Enhanced/IrradianceJob.cs: a map's irradiance bake on a
// worker thread, while the load waits for it and shows its progress:
//
//   start -> worker: input (IrradianceScene::build) -> irradiance_bake::bake
//            -> result | failure
//   load:    wait(100 ms) -> progress -> "PREPARING LIGHTING 40%" -> wait ...
//
// The engine's bake reports nothing, so the progress is an estimate: the
// input takes the first input_share, the bake the rest, at its work (probes x
// rays x passes) over the rate the last bake ran at. Past steady it slows
// down and never shows done before it is. Any failure (out of memory
// included) ends the job without a volume; nothing is thrown.
//
// The worker is detached: a job destroyed (left) ends unseen, its state
// shared with it; the input and bake functions must own what they read. A
// job destroyed before its input is built never bakes; one destroyed mid-bake
// stops within a probe's rays (settings.cancel, a C++ deviation) and ends
// without a volume.
//
// One bake at a time: a job started after `previous` cancels it and waits on
// its worker's end before building its input.

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>

#include "retroeng/render/irradiance_bake.h"
#include "retroeng/render/irradiance_volume.h"
#include "render/enhanced/irradiance_scene.h"

namespace skynet::enhanced {

class IrradianceJob {
public:
    using InputFn = std::function<std::optional<IrradianceInput>()>;
    using BakeFn =
        std::function<retroeng::render::IrradianceVolume(const IrradianceInput&)>;

    /// The share of the bar the input takes.
    static constexpr float input_share = 0.1f;
    /// What the input is guessed to take (s): measured 0.5 s on a desktop.
    static constexpr double input_guess_seconds = 0.5;
    /// Rays a second a thread before any bake ran: MAP.231 on a desktop, 19 M
    /// rays in 0.8 s on 20 threads.
    static constexpr double default_rate = 1.2e6;
    /// The estimate is followed up to this fraction, then the bar slows
    /// towards ceiling.
    static constexpr float steady = 0.9f;
    /// The bar's end while the work still runs.
    static constexpr float ceiling = 0.99f;
    /// failure() of a job whose input function gave none.
    static constexpr const char* no_input = "no input";
    /// failure() of a job that ran out of memory.
    static constexpr const char* out_of_memory = "out of memory";

    /// The rate (rays a second a thread) the next estimate takes: the last
    /// bake's.
    static double rate();
    /// Takes the rate an earlier run saved (save_rate): a phone's first bake
    /// of a session estimates at its own speed. A missing or bad file leaves
    /// the rate as it is.
    static void load_rate(const std::string& file);
    /// Saves `rate` (one number) for the next run; a failure is logged only.
    static void save_rate(const std::string& file, double rate);

    /// The bake's threads: every core but one, which the window and the load
    /// keep.
    static int threads();

    /// Starts the job: `input`, then `bake` (default irradiance_bake::bake on
    /// threads() threads), on a worker thread. A `previous` job is cancelled
    /// and its worker's end awaited first. The bake's settings.cancel is the
    /// job's: `bake` should pass it on.
    static std::unique_ptr<IrradianceJob> start(InputFn input, BakeFn bake = {},
                                                const IrradianceJob* previous = nullptr);
    /// Cancels the worker: it skips a bake not begun yet or stops one running.
    ~IrradianceJob();

    /// Waits up to `timeout`; true when the job is done.
    bool wait(std::chrono::milliseconds timeout) const;
    bool done() const;
    /// The bar, 0-1: 1 only when done.
    float progress() const;

    /// The bake's input once built (null: none, or not yet).
    const IrradianceInput* input() const;
    /// The volume; null until done, or when the job failed or had no input.
    std::shared_ptr<const retroeng::render::IrradianceVolume> result() const;
    /// Why the job ended without a volume (no_input, out_of_memory, an
    /// exception's message); empty otherwise.
    std::string failure() const;
    /// The input's and the bake's time (s), once done.
    double input_seconds() const;
    double bake_seconds() const;

    /// The bar's fraction `elapsed` seconds into work guessed at `expected`:
    /// linear up to steady, then easing towards ceiling (a slower device never
    /// sees it stop at 100 %).
    static float estimate(double elapsed, double expected);

    /// A bake's rays: every probe's, for the direct light and each bounce.
    static double work(const retroeng::render::IrradianceBakeSettings& settings);

private:
    struct State;

    explicit IrradianceJob(std::shared_ptr<State> state);
    static void run(const std::shared_ptr<State>& state,
                    const std::shared_ptr<State>& previous);

    std::shared_ptr<State> state_;
};

}  // namespace skynet::enhanced
