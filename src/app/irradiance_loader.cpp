#include "app/irradiance_loader.h"

#include <chrono>
#include <filesystem>
#include <system_error>
#include <utility>

#include "retroeng/core/log.h"
#include "retroeng/render/irradiance_volume.h"

#include "app/app_format.h"
#include "app/data_check.h"
#include "app/loading_screen.h"
#include "formats/game_data.h"
#include "formats/map_file.h"
#include "render/enhanced/irradiance_files.h"
#include "render/enhanced/irradiance_job.h"
#include "render/enhanced/irradiance_scene.h"
#include "render/level.h"
#include "storage/user_folder.h"
#include "world/baking/map_block.h"

namespace skynet::app {

namespace {

namespace fs = std::filesystem;
using enhanced::IrradianceFiles;
using enhanced::IrradianceJob;
using enhanced::IrradianceScene;
using retroeng::Log;
using retroeng::render::IrradianceVolume;

constexpr const char* render_log = "Render";
/// The level's bar the bake fills: up to its next stage ("Building the
/// robots...").
constexpr float lighting_bar = 1.0f / 3.0f;
constexpr const char* rate_file = "bake-rate.txt";
/// A long step's loading frames this far apart (a bake waiting on its worker).
constexpr std::chrono::milliseconds loading_frame_gap{100};
constexpr int percent = 100;
constexpr int bytes_per_kb = 1024;

std::string volume_line(const IrradianceVolume& v) {
    return std::to_string(v.size_x()) + "x" + std::to_string(v.size_y()) + "x" +
           std::to_string(v.size_z()) + " probes every " + fixed(v.spacing(), 0) +
           " u";
}

}  // namespace

IrradianceLoader::IrradianceLoader(DataPrint& print, LoadingScreen& loading,
                                   std::function<Wait()> poll)
    : print_(print), loading_(loading), poll_(std::move(poll)) {}

IrradianceLoader::Volume IrradianceLoader::load(
    const Level& map, const std::shared_ptr<formats::GameData>& data,
    Look look) {
    const std::string* print = print_.of(*data);
    if (print == nullptr) {
        return nullptr;
    }

    const std::chrono::steady_clock::time_point clock =
        std::chrono::steady_clock::now();
    const std::string key =
        IrradianceFiles::key_of(*print, IrradianceFiles::map_hash_of(map.block()));
    const std::string file = IrradianceFiles::path_of(
        storage::cache_folder(), data->game(), key, map.number());
    if (std::shared_ptr<const IrradianceVolume> volume = IrradianceFiles::read(file)) {
        Log::info(render_log, "Baked light on " + map_name(map.number()) + ": " +
                                  volume_line(*volume) + ", read in " +
                                  fixed(seconds_since(clock) * 1000.0, 0) +
                                  " ms (" + key + ")");
        return volume;
    }

    if (look != Look::Enhanced) {
        Log::info(render_log, "Baked light on " + map_name(map.number()) +
                                  ": none yet (" + key +
                                  "), baked at an ENHANCED load");
        return nullptr;
    }
    return bake(map, data, file);
}

std::shared_ptr<IrradianceJob> IrradianceLoader::job_of(
    const Level& map, const std::shared_ptr<formats::GameData>& data,
    const std::string& file) {
    // One bake at a time (repeated back-outs never stack bakes): the one left
    // behind is resumed for its map; another map cancels it and its job
    // bakes once the left worker has ended (within a probe's rays).
    if (left_ && left_file_ == file) {
        return std::move(left_);
    }

    // The worker owns what it reads: a job left behind outlives the level.
    auto block = std::make_shared<const baking::MapBlock>(map.block());
    auto map_file = std::make_shared<const formats::MapFile>(map.map());
    const std::shared_ptr<const formats::GameData> read = data;
    const int number = map.number();
    std::shared_ptr<IrradianceJob> job =
        IrradianceJob::start([read, block, map_file, number] {
            return IrradianceScene::build(*read, *block, *map_file, number);
        }, {}, left_.get());
    left_.reset();
    return job;
}

IrradianceLoader::Volume IrradianceLoader::bake(
    const Level& map, const std::shared_ptr<formats::GameData>& data,
    const std::string& file) {
    const std::string name = map_name(map.number());
    if (failed_.count(file) != 0) {
        Log::info(render_log, "Baked light on " + name +
                                  ": its bake failed this session; the even ambient");
        return nullptr;
    }

    const std::string rates =
        (fs::u8path(storage::cache_folder()) / IrradianceFiles::folder /
         rate_file)
            .u8string();
    if (!rate_read_) {
        IrradianceJob::load_rate(rates);
        rate_read_ = true;
    }

    const std::chrono::steady_clock::time_point clock =
        std::chrono::steady_clock::now();

    std::shared_ptr<IrradianceJob> job = job_of(map, data, file);
    if (wait_for(*job) == BakeWait::abandoned) {
        // The worker goes on unseen (detached); the next load of the map
        // waits for it again.
        left_ = job;
        left_file_ = file;
        Log::info(render_log, "Baked light on " + name + ": left after " +
                                  fixed(seconds_since(clock), 1) +
                                  " s; the even ambient");
        return nullptr;
    }

    std::shared_ptr<const IrradianceVolume> volume = job->result();
    if (!volume) {
        failed_.insert(file);
        Log::warn(render_log, "Baked light on " + name + ": the bake failed (" +
                                  job->failure() + "); the even ambient");
        return nullptr;
    }

    draw_lighting(1.0f);
    loading_.log(name + "'s light bake");
    IrradianceJob::save_rate(rates, IrradianceJob::rate());
    std::string saved = "not saved";
    if (IrradianceFiles::write(*volume, file)) {
        std::error_code error;
        saved = std::to_string(fs::file_size(fs::u8path(file), error) / bytes_per_kb) +
                " KB saved";
    }
    const enhanced::IrradianceInput& input = *job->input();
    Log::info(render_log,
              "Baked light on " + name + ": " + volume_line(*volume) + ", " +
                  std::to_string(input.triangles) + " triangles, " +
                  std::to_string(input.lamps.size()) + " lamps, " +
                  std::to_string(IrradianceJob::threads()) + " threads; input " +
                  fixed(job->input_seconds(), 2) + " s, bake " +
                  fixed(job->bake_seconds(), 2) + " s, " +
                  fixed(seconds_since(clock), 2) + " s in all; " + saved);
    return volume;
}

IrradianceLoader::BakeWait IrradianceLoader::wait_for(const IrradianceJob& job) {
    while (!job.wait(loading_frame_gap)) {
        if (poll_() == Wait::abandon) {
            return BakeWait::abandoned;
        }
        draw_lighting(job.progress());
    }
    return BakeWait::done;
}

void IrradianceLoader::draw_lighting(float progress) {
    if (loading_.hidden()) {
        return;
    }
    loading_.draw("PREPARING LIGHTING " +
                      std::to_string(static_cast<int>(progress * percent)) +
                      "%",
                  progress * lighting_bar);
}

}  // namespace skynet::app
