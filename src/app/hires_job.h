#pragma once

// Port of HiresJob (beside HiresTextures.cs in the C# tree): GENERATE HI-RES
// TEXTURES as a background job on the pool (JobSystem::shared()): Real-ESRGAN
// fetched and checked into cache/realesrgan beside the game
// (retroeng::platform::ToolInstall), then HiresTextures::generate. status()
// is the MODS screen's progress line.
//
// The job keeps its data (a shared GameData) alive: the game may switch to
// another data set while the mod is being made.

#include <atomic>
#include <exception>
#include <memory>
#include <optional>
#include <set>
#include <string>

#include "retroeng/core/job_system.h"
#include "retroeng/platform/tool_install.h"
#include "formats/game_data.h"
#include "ui/menu/menu_actions.h"

namespace skynet::app {

class HiresJob final : public menu::MenuJob {
public:
    /// Starts making the mod for `data`: the tool goes to `cache_dir`, the mod
    /// to `mods_dir`. `release`: the tool's (none: no upscaler here).
    /// `banks`: only those TEXTURE banks (else every one).
    static std::unique_ptr<HiresJob> start(
        std::shared_ptr<formats::GameData> data, std::string mods_dir,
        std::string cache_dir,
        std::optional<retroeng::platform::ToolRelease> release,
        std::optional<std::set<int>> banks = std::nullopt);

    ~HiresJob() override;

    std::string status() const override;
    menu::MenuJobState state() const override;
    std::optional<std::string> error() const override;
    std::string mod_name() const override;
    void cancel() override;

    /// Blocks until the job ends (the command line's run).
    void wait();

    /// What the MODS screen says when it fails (the log has the whole story).
    static std::string explain(const std::exception& failure);

private:
    struct Shared;

    explicit HiresJob(std::shared_ptr<Shared> shared);

    std::shared_ptr<Shared> shared_;
    retroeng::JobHandle handle_;
};

}  // namespace skynet::app
