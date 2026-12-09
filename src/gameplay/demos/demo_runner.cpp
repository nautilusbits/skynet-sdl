// Port of SkyNet.Game/Demos/DemoRunner.cs.

#include "gameplay/demos/demo_runner.h"

#include <chrono>
#include <utility>

#include "retroeng/core/command_registry.h"
#include "formats/game_data.h"
#include "gameplay/demos/session_hash.h"
#include "gameplay/campaign/session_commands.h"

namespace skynet::demos {

HeadlessCampaign::HeadlessCampaign(formats::GameData& data)
    : session_(data),
      vehicles_(session_),
      controls_(campaign::CampaignControls::create()),
      commands_() {
    session_.auto_restart = false;
    session_.set_listener(this);
    campaign::SessionCommands::register_commands(
        commands_, [this]() -> campaign::GameSession& { return session_; });
}

void HeadlessCampaign::map_entered(campaign::GameSession& session) {
    (void)session;
    vehicles_.map_entered();
}

CampaignRecorder* HeadlessCampaign::listen(
    std::unique_ptr<CampaignRecorder> recorder) {
    CampaignRecorder* raw = recorder.get();
    recorders_.push_back(std::move(recorder));
    commands_.executed = [raw](const retroeng::commands::Command& command,
                               const std::vector<std::string>& words) {
        raw->command(command, words);
    };
    return raw;
}

CampaignRecorder* HeadlessCampaign::record_mission(
    int mission, std::optional<int> map, const std::string& path,
    enemies::DifficultyLevel difficulty) {
    session_.set_difficulty(enemies::Difficulty::of(difficulty));
    retroeng::DemoData demo = CampaignDemo::create(
        session_, controls_, difficulty, "", false);
    CampaignDemo::set_mission_start(demo, session_, mission, map);
    CampaignDemo::begin(session_, demo);
    return listen(
        std::make_unique<CampaignRecorder>(std::move(demo), path));
}

CampaignRecorder* HeadlessCampaign::record_save(
    const campaign::SaveGame& save, const std::string& path,
    enemies::DifficultyLevel difficulty) {
    retroeng::DemoData demo = CampaignDemo::create(
        session_, controls_, difficulty, "", false);
    CampaignDemo::set_save_start(demo, save);
    CampaignDemo::begin(session_, demo);
    return listen(
        std::make_unique<CampaignRecorder>(std::move(demo), path));
}

void HeadlessCampaign::tick(CampaignRecorder* recorder,
                            const retroeng::TickInput& input) {
    if (recorder != nullptr) {
        recorder->before_tick(level_of(session_.difficulty()),
                              session_.robot_ai(), session_.full_pickups);
    }
    controls_.tick(session_, input);
    if (recorder != nullptr) {
        recorder->after_tick(session_, input);
    }
}

enemies::DifficultyLevel HeadlessCampaign::level_of(
    const enemies::Difficulty& d) {
    return enemies::Difficulty::level_of(d);
}

DemoRun HeadlessCampaign::play(
    formats::GameData& data, const retroeng::DemoData& demo, bool to_the_end,
    const std::function<void(int, campaign::GameSession&)>& each) {
    std::vector<std::string> warnings;
    if (const std::optional<std::string> why =
            CampaignDemo::refusal(demo, data, "", false, warnings)) {
        throw retroeng::DemoFormatException(*why);
    }

    const auto clock = std::chrono::steady_clock::now();
    HeadlessCampaign game(data);
    CampaignDemo::begin(game.session(), demo);
    CampaignPlayback playback(demo, game.controls());
    while (!playback.done()) {
        const int tick_number = playback.cursor().tick;
        const retroeng::DemoDesync* found = playback.step(
            game.session(), [&game](const std::string& text) {
                CampaignDemo::apply(game.session(), text, game.commands());
            });
        if (each) {
            each(tick_number, game.session());
        }
        if (found != nullptr && !to_the_end) {
            break;
        }
    }

    DemoRun run;
    run.ticks = playback.cursor().tick;
    if (const retroeng::DemoDesync* desync = playback.desync()) {
        run.desync = *desync;
    }
    run.fingerprint = SessionHash::fingerprint(game.session());
    run.seconds = std::chrono::duration<double>(
                      std::chrono::steady_clock::now() - clock)
                      .count();
    run.warnings = std::move(warnings);
    return run;
}

}  // namespace skynet::demos
