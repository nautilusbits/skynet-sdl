// Port of SkyNet.Game.Tests/Enhanced/IrradianceJobTests.cs: a map's bake off
// the load's thread: its estimated progress, its result, and a failure (out
// of memory included) that ends it without a volume and without throwing.

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <filesystem>
#include <fstream>
#include <memory>
#include <mutex>
#include <new>
#include <random>
#include <stdexcept>
#include <thread>

#include "retroeng/render/irradiance_bake.h"
#include "render/enhanced/irradiance_job.h"
#include "support/test_support.h"

namespace skynet_tests {

namespace {

namespace fs = std::filesystem;
using retroeng::Vec3;
using retroeng::render::IrradianceVolume;
using skynet::enhanced::IrradianceInput;
using skynet::enhanced::IrradianceJob;
using skynet::enhanced::LightPreset;

constexpr std::chrono::milliseconds long_wait{30000};

bool near(float a, float b, float tolerance = 1e-5f) {
    return std::fabs(a - b) <= tolerance;
}

IrradianceInput input(int rays = 8) {
    IrradianceInput i;
    i.map = 231;
    i.preset = LightPreset::Interior;
    i.settings.min = Vec3{};
    i.settings.max = Vec3{100, 100, 100};
    i.settings.spacing = 50.0f;
    i.settings.rays = rays;
    i.settings.bounces = 1;
    return i;
}

/// A gate the bake waits at until the test opens it.
struct Gate {
    std::mutex mutex;
    std::condition_variable opened;
    bool open = false;

    void wait() {
        std::unique_lock<std::mutex> lock(mutex);
        opened.wait_for(lock, long_wait, [this] { return open; });
    }
    void set() {
        {
            std::lock_guard<std::mutex> lock(mutex);
            open = true;
        }
        opened.notify_all();
    }
};

void estimate_follows_the_guess_then_eases_below_the_ceiling() {
    CHECK(near(0.0f, IrradianceJob::estimate(0.0, 2.0)));
    CHECK(near(0.5f, IrradianceJob::estimate(1.0, 2.0)));
    CHECK(near(IrradianceJob::steady, IrradianceJob::estimate(1.8, 2.0)));

    // A slower device: past the guess the bar still moves, never to the end.
    const float over = IrradianceJob::estimate(2.0, 2.0);
    const float later = IrradianceJob::estimate(20.0, 2.0);
    CHECK((over >= IrradianceJob::steady && over <= IrradianceJob::ceiling));
    CHECK(later > over);
    CHECK(later <= IrradianceJob::ceiling);
}

void work_counts_every_probes_rays_for_each_pass() {
    // 100 u every 50 u: 3 probes an axis; 8 rays; the direct pass and one
    // bounce.
    CHECK(IrradianceJob::work(input().settings) == 3.0 * 3 * 3 * 8 * 2);
}

void progress_rises_while_the_bake_runs_and_ends_done() {
    auto release = std::make_shared<Gate>();
    const std::unique_ptr<IrradianceJob> job = IrradianceJob::start(
        [] { return input(); },
        [release](const IrradianceInput& i) {
            release->wait();
            return retroeng::render::irradiance_bake::bake(i.meshes, i.lamps,
                                                           i.settings);
        });

    // Waiting on the bake: the input's share is done, the bar below the end.
    const auto until = std::chrono::steady_clock::now() + long_wait;
    while (job->input() == nullptr && std::chrono::steady_clock::now() < until) {
        std::this_thread::yield();
    }
    CHECK(!job->wait(std::chrono::milliseconds(20)));
    const float progress = job->progress();
    CHECK((progress >= IrradianceJob::input_share && progress <= IrradianceJob::ceiling));

    release->set();
    CHECK(job->wait(long_wait));
    CHECK(job->progress() == 1.0f);
    CHECK(job->result() != nullptr);
    CHECK(job->failure().empty());
    CHECK((job->input() != nullptr &&
           job->input()->settings.max_degree_of_parallelism == IrradianceJob::threads()));
}

void out_of_memory_ends_without_a_volume() {
    const std::unique_ptr<IrradianceJob> job = IrradianceJob::start(
        [] { return input(); },
        [](const IrradianceInput&) -> IrradianceVolume { throw std::bad_alloc(); });

    CHECK(job->wait(long_wait));
    CHECK(job->result() == nullptr);
    CHECK_EQ(std::string(IrradianceJob::out_of_memory), job->failure());
}

void no_input_or_a_broken_one_ends_without_a_volume() {
    const std::unique_ptr<IrradianceJob> none =
        IrradianceJob::start([] { return std::optional<IrradianceInput>(); });
    const std::unique_ptr<IrradianceJob> broken =
        IrradianceJob::start([]() -> std::optional<IrradianceInput> {
            throw std::runtime_error("no palette");
        });

    CHECK((none->wait(long_wait) && broken->wait(long_wait)));
    CHECK(none->result() == nullptr);
    CHECK_EQ(std::string(IrradianceJob::no_input), none->failure());
    CHECK(broken->result() == nullptr);
    CHECK_EQ(std::string("no palette"), broken->failure());
}

void a_job_left_while_its_input_builds_never_bakes() {
    auto release = std::make_shared<Gate>();
    auto baked = std::make_shared<std::atomic<bool>>(false);
    auto token = std::make_shared<int>(0);
    const std::weak_ptr<int> worker = token;
    std::unique_ptr<IrradianceJob> job = IrradianceJob::start(
        [release] {
            release->wait();
            return std::optional<IrradianceInput>(input());
        },
        [baked, token](const IrradianceInput&) -> IrradianceVolume {
            baked->store(true);
            throw std::runtime_error("baked");
        });
    token.reset();

    // The player backs out: the worker ends (its functions freed) unbaked.
    job.reset();
    release->set();
    const auto until = std::chrono::steady_clock::now() + long_wait;
    while (!worker.expired() && std::chrono::steady_clock::now() < until) {
        std::this_thread::yield();
    }
    CHECK(worker.expired());
    CHECK(!baked->load());
}

void a_job_left_mid_bake_stops_at_once() {
    // A bake of many seconds (dense probes, many rays) on the engine.
    constexpr auto prompt = std::chrono::seconds(2);
    IrradianceInput big = input(1024);
    big.settings.spacing = 2.0f;
    big.settings.bounces = 3;
    auto stopped = std::make_shared<std::atomic<bool>>(false);
    auto token = std::make_shared<int>(0);
    const std::weak_ptr<int> worker = token;
    std::unique_ptr<IrradianceJob> job = IrradianceJob::start(
        [big] { return std::optional<IrradianceInput>(big); },
        [stopped, token](const IrradianceInput& i) -> IrradianceVolume {
            try {
                return retroeng::render::irradiance_bake::bake(i.meshes, i.lamps,
                                                               i.settings);
            } catch (const retroeng::render::BakeCancelled&) {
                stopped->store(true);
                throw;
            }
        });
    token.reset();
    const auto until = std::chrono::steady_clock::now() + long_wait;
    while (job->input() == nullptr && std::chrono::steady_clock::now() < until) {
        std::this_thread::yield();
    }

    // The player loads another map: the worker ends (its functions freed)
    // within a probe's time, its bake cancelled.
    const auto left = std::chrono::steady_clock::now();
    job.reset();
    while (!worker.expired() && std::chrono::steady_clock::now() - left < prompt) {
        std::this_thread::yield();
    }
    CHECK(worker.expired());
    CHECK(stopped->load());
}

void a_job_after_a_left_one_waits_for_its_end() {
    // The first bake stops only when cancelled, and then slowly (the gate).
    auto release = std::make_shared<Gate>();
    auto asked = std::make_shared<std::atomic<bool>>(false);
    std::unique_ptr<IrradianceJob> first = IrradianceJob::start(
        [] { return std::optional<IrradianceInput>(input()); },
        [release, asked](const IrradianceInput& i) -> IrradianceVolume {
            const auto until = std::chrono::steady_clock::now() + long_wait;
            while (!(i.settings.cancel != nullptr && i.settings.cancel->load()) &&
                   std::chrono::steady_clock::now() < until) {
                std::this_thread::yield();
            }
            asked->store(true);
            release->wait();
            throw retroeng::render::BakeCancelled();
        });
    const auto until = std::chrono::steady_clock::now() + long_wait;
    while (first->input() == nullptr && std::chrono::steady_clock::now() < until) {
        std::this_thread::yield();
    }

    // Another map: the first is cancelled, the second builds nothing until
    // the first has ended (one bake at a time).
    auto built = std::make_shared<std::atomic<bool>>(false);
    const std::unique_ptr<IrradianceJob> second = IrradianceJob::start(
        [built] {
            built->store(true);
            return std::optional<IrradianceInput>(input());
        },
        {}, first.get());
    first.reset();
    while (!asked->load() && std::chrono::steady_clock::now() < until) {
        std::this_thread::yield();
    }
    CHECK(asked->load());
    CHECK(!second->wait(std::chrono::milliseconds(50)));
    CHECK(!built->load());

    release->set();
    CHECK(second->wait(long_wait));
    CHECK(built->load());
    CHECK(second->result() != nullptr);
}

void measured_rate_is_kept_across_runs() {
    std::random_device seed;
    const fs::path dir =
        fs::temp_directory_path() / ("skynet-rate-" + std::to_string(seed()));
    const std::string file = (dir / "lighting" / "bake-rate.txt").u8string();
    const double before = IrradianceJob::rate();

    // No file, or one that is not a rate: the default stays.
    IrradianceJob::load_rate(file);
    CHECK(IrradianceJob::rate() == before);
    fs::create_directories(fs::u8path(file).parent_path());
    {
        std::ofstream out(fs::u8path(file));
        out << "fast";
    }
    IrradianceJob::load_rate(file);
    CHECK(IrradianceJob::rate() == before);

    // A phone's rate saved, then read at the next start.
    fs::remove(fs::u8path(file));
    IrradianceJob::save_rate(file, 2.5e5);
    IrradianceJob::load_rate(file);
    CHECK(IrradianceJob::rate() == 2.5e5);
    IrradianceJob::save_rate(file, before);
    IrradianceJob::load_rate(file);
    CHECK(IrradianceJob::rate() == before);

    std::error_code error;
    fs::remove_all(dir, error);
}

void threads_leave_a_core_free() {
    const int cores = static_cast<int>(std::thread::hardware_concurrency());
    CHECK_EQ(std::max(1, cores - 1), IrradianceJob::threads());
}

}  // namespace

TEST_SUITE("irradiance_job") {

TEST_CASE("irradiance_job: estimate follows the guess then eases below the ceiling") {
    estimate_follows_the_guess_then_eases_below_the_ceiling();
}

TEST_CASE("irradiance_job: work counts every probes rays for each pass") {
    work_counts_every_probes_rays_for_each_pass();
}

TEST_CASE("irradiance_job: progress rises while the bake runs and ends done") {
    progress_rises_while_the_bake_runs_and_ends_done();
}

TEST_CASE("irradiance_job: out of memory ends without a volume") {
    out_of_memory_ends_without_a_volume();
}

TEST_CASE("irradiance_job: no input or a broken one ends without a volume") {
    no_input_or_a_broken_one_ends_without_a_volume();
}

TEST_CASE("irradiance_job: a job left while its input builds never bakes") {
    a_job_left_while_its_input_builds_never_bakes();
}

TEST_CASE("irradiance_job: a job left mid bake stops at once") {
    a_job_left_mid_bake_stops_at_once();
}

TEST_CASE("irradiance_job: a job after a left one waits for its end") {
    a_job_after_a_left_one_waits_for_its_end();
}

TEST_CASE("irradiance_job: measured rate is kept across runs") {
    measured_rate_is_kept_across_runs();
}

TEST_CASE("irradiance_job: threads leave a core free") {
    threads_leave_a_core_free();
}

}  // TEST_SUITE

}  // namespace skynet_tests
