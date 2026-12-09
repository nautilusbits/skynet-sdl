#pragma once

// Port of SkyNet.Game/Demos/DemoRunner.cs: a headless campaign session wired as
// the app wires its own (the vehicle rig, the controls, the session commands),
// for recording and playing demos in tests and tools, and Play(), which runs a
// demo as fast as it goes.

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "retroeng/core/command_registry.h"
#include "retroeng/core/demo_file.h"
#include "retroeng/core/loop.h"
#include "gameplay/campaign/campaign_controls.h"
#include "gameplay/campaign/game_session.h"
#include "gameplay/demos/campaign_demo.h"
#include "gameplay/enemies/difficulty.h"
#include "gameplay/vehicles/vehicle_rig.h"

namespace skynet::formats {
class GameData;
}

namespace skynet::demos {

/// What a headless playback found: the ticks played, the first desync (null:
/// none), the final state's fingerprint, the time it took and the header's
/// warnings.
struct DemoRun {
    int ticks = 0;
    std::optional<retroeng::DemoDesync> desync;
    std::uint64_t fingerprint = 0;
    double seconds = 0.0;
    std::vector<std::string> warnings;
};

/// A campaign session with no window, renderer or sound, wired as the app
/// wires its own: the vehicle rig (boarded on every map entry), the controls,
/// the session commands, RESTART MISSION held for the player. Demos are
/// recorded and played on it by tests and tools, the same ticks the app runs.
class HeadlessCampaign : public campaign::SessionListener {
public:
    explicit HeadlessCampaign(formats::GameData& data);

    HeadlessCampaign(const HeadlessCampaign&) = delete;
    HeadlessCampaign& operator=(const HeadlessCampaign&) = delete;

    campaign::GameSession& session() noexcept { return session_; }
    vehicles::VehicleRig& vehicles() noexcept { return vehicles_; }
    campaign::CampaignControls& controls() noexcept { return controls_; }
    retroeng::commands::CommandRegistry& commands() noexcept {
        return commands_;
    }

    void map_entered(campaign::GameSession& session) override;

    /// A recording of this session from now: mission `mission` started (on
    /// `map`) with the kit and generator as they stand. The recorder lives as
    /// long as this campaign.
    CampaignRecorder* record_mission(
        int mission, std::optional<int> map, const std::string& path,
        enemies::DifficultyLevel difficulty = enemies::DifficultyLevel::Medium);

    /// A recording from `save`, loaded into this (fresh) session.
    CampaignRecorder* record_save(
        const campaign::SaveGame& save, const std::string& path,
        enemies::DifficultyLevel difficulty = enemies::DifficultyLevel::Medium);

    /// One recorded tick.
    void tick(CampaignRecorder* recorder, const retroeng::TickInput& input);

    /// The level of a difficulty's multipliers.
    static enemies::DifficultyLevel level_of(const enemies::Difficulty& d);

    /// Plays `demo` on a fresh headless session of `data` as fast as it goes;
    /// stops at the first desync unless `to_the_end`. `each` sees the session
    /// after every tick (analysis).
    static DemoRun play(
        formats::GameData& data, const retroeng::DemoData& demo,
        bool to_the_end = false,
        const std::function<void(int, campaign::GameSession&)>& each = {});

private:
    CampaignRecorder* listen(
        std::unique_ptr<CampaignRecorder> recorder);

    campaign::GameSession session_;
    vehicles::VehicleRig vehicles_;
    campaign::CampaignControls controls_;
    retroeng::commands::CommandRegistry commands_;
    std::vector<std::unique_ptr<CampaignRecorder>> recorders_;
};

}  // namespace skynet::demos
