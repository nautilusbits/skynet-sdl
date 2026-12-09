// Port of SkyNet.Game/Enhanced/IrradianceJob.cs (see the header).

#include "render/enhanced/irradiance_job.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <new>
#include <sstream>
#include <system_error>
#include <thread>

#include "retroeng/core/log.h"
#include "retroeng/core/thread_stack.h"

namespace skynet::enhanced {

namespace {

namespace fs = std::filesystem;
using Clock = std::chrono::steady_clock;
using retroeng::render::IrradianceBakeSettings;
using retroeng::render::IrradianceVolume;

constexpr const char* log_area = "Render";
/// Digits that write a double back exactly (C#'s "R").
constexpr int round_trip_digits = 17;
/// failure() of a job destroyed before or during its bake.
constexpr const char* left_unbaked = "left";

// The rate (rays a second a thread) the last bake ran at: the next estimate's.
std::atomic<double> last_rate{IrradianceJob::default_rate};

double seconds_between(Clock::time_point from, Clock::time_point to) {
    return std::chrono::duration<double>(to - from).count();
}

}  // namespace

struct IrradianceJob::State {
    InputFn input_fn;
    BakeFn bake_fn;
    Clock::time_point started = Clock::now();
    // Set by the job's destructor (or a job started after it): nobody waits
    // for the bake; the engine's bake reads it as its cancel.
    std::atomic<bool> left{false};

    mutable std::mutex mutex;
    mutable std::condition_variable finished;
    bool done = false;

    // Set once by the worker before has_input; read-only after.
    std::optional<IrradianceInput> input;
    std::atomic<bool> has_input{false};
    std::atomic<bool> baking{false};
    std::atomic<double> expected{0.0};
    Clock::time_point bake_start;

    // Under mutex.
    std::shared_ptr<const IrradianceVolume> result;
    std::string failure;
    double input_seconds = 0.0;
    double bake_seconds = 0.0;
};

double IrradianceJob::rate() { return last_rate.load(); }

void IrradianceJob::load_rate(const std::string& file) {
    std::ifstream stream(fs::u8path(file));
    if (!stream) {
        return;
    }

    std::stringstream text;
    text << stream.rdbuf();
    std::istringstream number(text.str());
    number.imbue(std::locale::classic());
    double value = 0.0;
    if (!(number >> value) || !std::isfinite(value) || value <= 0.0) {
        return;
    }
    number >> std::ws;
    if (!number.eof()) {
        return;
    }
    last_rate.store(value);
}

void IrradianceJob::save_rate(const std::string& file, double rate) {
    const fs::path path = fs::u8path(file);
    std::error_code error;
    fs::create_directories(path.parent_path(), error);
    std::ofstream stream(path, std::ios::trunc);
    stream.imbue(std::locale::classic());
    stream.precision(round_trip_digits);
    stream << rate;
    stream.close();
    if (error || !stream) {
        retroeng::Log::warn(log_area, path.filename().u8string() + " not saved");
    }
}

int IrradianceJob::threads() {
    const int cores = static_cast<int>(std::thread::hardware_concurrency());
    return std::max(1, cores - 1);
}

IrradianceJob::IrradianceJob(std::shared_ptr<State> state)
    : state_(std::move(state)) {}

IrradianceJob::~IrradianceJob() { state_->left.store(true); }

std::unique_ptr<IrradianceJob> IrradianceJob::start(InputFn input, BakeFn bake,
                                                    const IrradianceJob* previous) {
    auto state = std::make_shared<State>();
    state->input_fn = std::move(input);
    state->bake_fn = bake ? std::move(bake) : [](const IrradianceInput& i) {
        return retroeng::render::irradiance_bake::bake(i.meshes, i.lamps,
                                                       i.settings);
    };

    // The job replaced stops now; its worker's end is awaited on the new one.
    std::shared_ptr<State> before;
    if (previous != nullptr) {
        before = previous->state_;
        before->left.store(true);
    }

    std::unique_ptr<IrradianceJob> job(new IrradianceJob(state));
    std::thread([state, before] {
        retroeng::keep_crash_stack();
        run(state, before);
    }).detach();
    return job;
}

void IrradianceJob::run(const std::shared_ptr<State>& state,
                        const std::shared_ptr<State>& previous) {
    // One bake at a time: the cancelled one ends within a probe's rays.
    if (previous) {
        std::unique_lock<std::mutex> lock(previous->mutex);
        previous->finished.wait(lock, [&previous] { return previous->done; });
    }

    std::shared_ptr<const IrradianceVolume> result;
    std::string failure;
    double input_seconds = 0.0;
    double bake_seconds = 0.0;
    try {
        std::optional<IrradianceInput> input = state->input_fn();
        input_seconds = seconds_between(state->started, Clock::now());
        if (!input) {
            failure = no_input;
        } else if (state->left.load()) {
            // Backed out while the input built: the bake would go unseen.
            failure = left_unbaked;
        } else {
            const int count = threads();
            input->settings.max_degree_of_parallelism = count;
            input->settings.cancel = &state->left;
            state->input = std::move(input);
            state->has_input.store(true);

            const double rays = work(state->input->settings);
            state->expected.store(rays / (last_rate.load() * count));
            state->bake_start = Clock::now();
            state->baking.store(true);

            result = std::make_shared<const IrradianceVolume>(
                state->bake_fn(*state->input));
            bake_seconds =
                seconds_between(state->started, Clock::now()) - input_seconds;
            if (bake_seconds > 0.0) {
                last_rate.store(rays / bake_seconds / count);
            }
        }
    } catch (const retroeng::render::BakeCancelled&) {
        // Left mid-bake: unseen, not a failed bake.
        result.reset();
        failure = left_unbaked;
    } catch (const std::bad_alloc&) {
        // Out of memory, a bad mesh, anything: the map keeps its even ambient.
        result.reset();
        failure = out_of_memory;
    } catch (const std::exception& e) {
        result.reset();
        failure = e.what();
    } catch (...) {
        result.reset();
        failure = "unknown";
    }

    {
        std::lock_guard<std::mutex> lock(state->mutex);
        state->result = std::move(result);
        state->failure = std::move(failure);
        state->input_seconds = input_seconds;
        state->bake_seconds = bake_seconds;
        state->done = true;
    }
    state->finished.notify_all();
}

bool IrradianceJob::wait(std::chrono::milliseconds timeout) const {
    std::unique_lock<std::mutex> lock(state_->mutex);
    return state_->finished.wait_for(lock, timeout,
                                     [this] { return state_->done; });
}

bool IrradianceJob::done() const {
    std::lock_guard<std::mutex> lock(state_->mutex);
    return state_->done;
}

float IrradianceJob::progress() const {
    if (done()) {
        return 1.0f;
    }

    const Clock::time_point now = Clock::now();
    if (!state_->baking.load()) {
        return input_share *
               estimate(seconds_between(state_->started, now), input_guess_seconds);
    }

    const double baking = seconds_between(state_->bake_start, now);
    return std::min(ceiling, input_share + (1.0f - input_share) *
                                               estimate(baking, state_->expected.load()));
}

const IrradianceInput* IrradianceJob::input() const {
    return state_->has_input.load() ? &*state_->input : nullptr;
}

std::shared_ptr<const IrradianceVolume> IrradianceJob::result() const {
    std::lock_guard<std::mutex> lock(state_->mutex);
    return state_->result;
}

std::string IrradianceJob::failure() const {
    std::lock_guard<std::mutex> lock(state_->mutex);
    return state_->failure;
}

double IrradianceJob::input_seconds() const {
    std::lock_guard<std::mutex> lock(state_->mutex);
    return state_->input_seconds;
}

double IrradianceJob::bake_seconds() const {
    std::lock_guard<std::mutex> lock(state_->mutex);
    return state_->bake_seconds;
}

float IrradianceJob::estimate(double elapsed, double expected) {
    if (expected <= 0.0) {
        return steady;
    }

    const double f = std::max(0.0, elapsed / expected);
    if (f <= steady) {
        return static_cast<float>(f);
    }

    // Past the guess: the rest of the way to the ceiling, halved every tenth
    // of the guess.
    const double over = (f - steady) / (1.0 - steady);
    return static_cast<float>(steady +
                              (ceiling - steady) * (1.0 - std::pow(0.5, over)));
}

double IrradianceJob::work(const IrradianceBakeSettings& settings) {
    const ProbeGrid g =
        IrradianceScene::probes_of(settings.max - settings.min, settings.spacing);
    return static_cast<double>(g.x) * g.y * g.z * settings.rays *
           (settings.bounces + 1);
}

}  // namespace skynet::enhanced
