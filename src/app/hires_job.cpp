#include "app/hires_job.h"

#include <cstdint>
#include <cstdio>
#include <exception>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <utility>

#include "retroeng/core/file_io.h"
#include "retroeng/core/log.h"
#include "retroeng/platform/esrgan_tool.h"
#include "assets/mods/hires_textures.h"
#include "assets/upscale/cancelled.h"

namespace skynet::app {
namespace {

/// Who asks for the release (GitHub refuses requests without one).
constexpr const char* user_agent = "skynet";
/// The hi-res textures' scale (x4plus makes it natively).
constexpr int scale = 4;

/// The status line, upper case: "DOWNLOADING THE UPSCALER x / y MB".
std::string download_line(std::int64_t got, std::int64_t total) {
    char text[96];
    if (total > 0) {
        std::snprintf(text, sizeof(text),
                      "DOWNLOADING THE UPSCALER %lld / %lld MB",
                      static_cast<long long>(got >> 20),
                      static_cast<long long>(total >> 20));
    } else {
        std::snprintf(text, sizeof(text), "DOWNLOADING THE UPSCALER %lld MB",
                      static_cast<long long>(got >> 20));
    }
    return text;
}

/// "PHASE done / all".
std::string progress_line(std::string_view phase, int done, int all) {
    char text[64];
    std::snprintf(text, sizeof(text), "%.*s %d / %d",
                  static_cast<int>(phase.size()), phase.data(), done, all);
    return text;
}

}  // namespace

struct HiresJob::Shared {
    std::shared_ptr<formats::GameData> data;
    std::string mods_dir;
    std::string cache_dir;
    std::optional<retroeng::platform::ToolRelease> release;
    std::optional<std::set<int>> banks;

    std::atomic<bool> cancelled{false};
    std::atomic<int> state{static_cast<int>(menu::MenuJobState::Running)};

    mutable std::mutex mutex;
    std::string status = "STARTING";
    std::optional<std::string> error;

    void set_status(std::string line) {
        const std::lock_guard<std::mutex> lock(mutex);
        status = std::move(line);
    }

    void finish(menu::MenuJobState end, std::optional<std::string> failure) {
        const std::lock_guard<std::mutex> lock(mutex);
        error = std::move(failure);
        status = error ? *error : (end == menu::MenuJobState::Cancelled
                                       ? "CANCELLED"
                                       : "HI-RES TEXTURES READY");
        state.store(static_cast<int>(end));
    }
};

std::unique_ptr<HiresJob> HiresJob::start(
    std::shared_ptr<formats::GameData> data, std::string mods_dir,
    std::string cache_dir,
    std::optional<retroeng::platform::ToolRelease> release,
    std::optional<std::set<int>> banks) {
    auto shared = std::make_shared<Shared>();
    shared->data = std::move(data);
    shared->mods_dir = std::move(mods_dir);
    shared->cache_dir = std::move(cache_dir);
    shared->release = std::move(release);
    shared->banks = std::move(banks);
    return std::unique_ptr<HiresJob>(new HiresJob(std::move(shared)));
}

HiresJob::HiresJob(std::shared_ptr<Shared> shared) : shared_(std::move(shared)) {
    const std::shared_ptr<Shared> state = shared_;
    handle_ = retroeng::JobSystem::shared().schedule(
        [state] {
            try {
                using retroeng::platform::EsrganModel;
                using retroeng::platform::EsrganTool;
                using retroeng::platform::ToolError;
                if (!state->release) {
                    throw mods::UpscaleFailed(
                        {ToolError::Start, "no upscaler on this platform"});
                }

                const std::string folder =
                    retroeng::path_join(state->cache_dir, "realesrgan");
                const retroeng::platform::ToolOutcome installed =
                    retroeng::platform::ToolInstall::install(
                        folder, *state->release, user_agent,
                        [state](std::int64_t got, std::int64_t total) {
                            state->set_status(download_line(got, total));
                        },
                        &state->cancelled);
                if (installed.error == ToolError::Cancelled) {
                    throw upscale::Cancelled();
                }
                if (installed.error != ToolError::None) {
                    throw mods::UpscaleFailed(installed);
                }

                const std::string work =
                    retroeng::path_join(state->cache_dir, "hires-work");
                const std::unique_ptr<retroeng::platform::ImageUpscaler>
                    upscaler = EsrganTool::upscaler(
                        retroeng::platform::ToolInstall::exe_in(
                            folder, *state->release),
                        retroeng::path_join(work, "frames"),
                        EsrganModel::X4Plus,
                        EsrganTool::factor(EsrganModel::X4Plus, scale));
                mods::HiresTextures::generate(
                    *state->data, state->mods_dir, work, *upscaler,
                    state->banks ? &*state->banks : nullptr,
                    [state](std::string_view phase, int done, int all) {
                        state->set_status(progress_line(phase, done, all));
                    },
                    &state->cancelled);
                state->finish(menu::MenuJobState::Done, std::nullopt);
            } catch (const upscale::Cancelled&) {
                state->finish(menu::MenuJobState::Cancelled, std::nullopt);
            } catch (const std::exception& failure) {
                retroeng::Log::warn(
                    "Textures", std::string(mods::HiresTextures::mod_name) +
                                    " failed: " + failure.what());
                state->finish(menu::MenuJobState::Failed, explain(failure));
            }
        },
        {}, retroeng::JobPriority::Background);
}

HiresJob::~HiresJob() = default;

std::string HiresJob::status() const {
    const std::lock_guard<std::mutex> lock(shared_->mutex);
    return shared_->status;
}

menu::MenuJobState HiresJob::state() const {
    return static_cast<menu::MenuJobState>(shared_->state.load());
}

std::optional<std::string> HiresJob::error() const {
    const std::lock_guard<std::mutex> lock(shared_->mutex);
    return shared_->error;
}

std::string HiresJob::mod_name() const { return mods::HiresTextures::mod_name; }

void HiresJob::cancel() {
    // The line keeps its last progress until the cancelled run reports; C#
    // only sets the token.
    shared_->cancelled.store(true);
}

void HiresJob::wait() { retroeng::JobSystem::shared().wait(handle_); }

std::string HiresJob::explain(const std::exception& failure) {
    using retroeng::platform::ToolError;
    const auto* tool = dynamic_cast<const mods::UpscaleFailed*>(&failure);
    if (tool == nullptr) {
        return "FAILED: SEE LOGS/SKYNET.LOG";
    }

    switch (tool->reason()) {
    case ToolError::Checksum:
        return "THE DOWNLOAD DID NOT VERIFY";
    case ToolError::Download:
    case ToolError::Unpack:
        return "DOWNLOAD FAILED: SEE LOGS/SKYNET.LOG";
    case ToolError::Start:
    case ToolError::Failed:
        return "NO VULKAN GPU OR THE UPSCALER FAILED: SEE LOGS";
    default:
        return "FAILED: SEE LOGS/SKYNET.LOG";
    }
}

}  // namespace skynet::app
