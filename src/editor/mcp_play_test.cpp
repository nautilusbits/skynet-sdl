#include "editor/mcp_play_test.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <exception>
#include <stdexcept>
#include <utility>

#include "retroeng/core/json.h"
#include "retroeng/core/log.h"
#include "retroeng/core/loop.h"
#include "assets/missions/mission_file.h"
#include "assets/missions/mission_table.h"
#include "editor/editor_session.h"
#include "editor/level_terrain.h"
#include "editor/preview_player.h"
#include "editor/preview_session.h"
#include "editor/shown_level.h"
#include "gameplay/campaign/campaign_controls.h"
#include "gameplay/campaign/game_session.h"
#include "gameplay/enemies/enemy.h"
#include "gameplay/enemies/robots.h"
#include "gameplay/player/player_controller.h"

namespace skynet::editor {

using retroeng::JsonItem;
using retroeng::editor::McpResult;

/// A play-test a tool started: the headless session, the ticks left, the keys
/// it holds and the answer the agent waits for.
struct McpPlayTest::Run {
    std::unique_ptr<PreviewSession> preview;
    std::uint64_t walk = 0;
    std::vector<std::string> lines;
    std::promise<McpResult> done;
    bool answered = false;
    int ticks_left = 0;
};

namespace {

int rounded(float value) {
    return static_cast<int>(std::nearbyint(value));
}

const char* phase_name(campaign::SessionPhase phase) {
    switch (phase) {
        case campaign::SessionPhase::Playing:
            return "Playing";
        case campaign::SessionPhase::Complete:
            return "Complete";
        case campaign::SessionPhase::Failed:
            return "Failed";
        case campaign::SessionPhase::CampaignOver:
            return "CampaignOver";
    }
    return "Playing";
}

JsonItem play_report(PreviewSession& preview,
                     const std::vector<std::string>& log) {
    campaign::GameSession& session = preview.session();
    JsonItem item = JsonItem::new_object();

    const retroeng::WorldInstance* instance = session.instance();
    item.add("instance",
             JsonItem::string_value(
                 instance != nullptr ? std::optional<std::string>(instance->id)
                                     : std::nullopt));
    item.add("map", session.map_number());
    item.add("phase", phase_name(session.phase()));
    item.add("seconds", rounded(session.clock()));
    item.add("health", static_cast<int>(session.soldier().health));
    item.add("alive", session.soldier().alive());

    const retroeng::Vec3 position = session.player().position;
    JsonItem placed = JsonItem::new_array();
    placed.add(static_cast<int>(position.x));
    placed.add(static_cast<int>(position.y));
    placed.add(static_cast<int>(position.z));
    item.add("position", std::move(placed));

    int robots = 0;
    int alive = 0;
    if (const enemies::Robots* all = session.robots()) {
        for (const std::unique_ptr<enemies::Enemy>& robot : all->all()) {
            ++robots;
            if (robot->alive()) {
                ++alive;
            }
        }
    }
    item.add("robots", robots);
    item.add("robotsAlive", alive);
    item.add("objectivesLeft", session.progress().left());
    item.add("objectives", session.progress().total());
    item.add("complete", session.progress().complete());
    item.add("failed", session.progress().failed());

    JsonItem lines = JsonItem::new_array();
    const std::size_t first = log.size() > 40 ? log.size() - 40 : 0;
    for (std::size_t i = first; i < log.size(); ++i) {
        lines.add(log[i]);
    }
    item.add("log", std::move(lines));
    return item;
}

}  // namespace

McpPlayTest::McpPlayTest(EditorSession& session, ShownLevel& shown,
                         PreviewPlayer& preview, LevelTerrain& terrain)
    : session_(session), shown_(shown), preview_(preview), terrain_(terrain) {}

McpPlayTest::~McpPlayTest() = default;

std::optional<std::string> McpPlayTest::refusal() const {
    if (run_) {
        return "A play-test is running";
    }
    if (preview_.running()) {
        return "A preview is running (Esc ends it)";
    }
    return std::nullopt;
}

std::future<McpResult> McpPlayTest::start(float seconds, PlayTestWalk walk) {
    const EditorWorld* const world = session_.world();
    std::optional<missions::Mission> mission;
    if (world != nullptr && !session_.arena_open()) {
        mission = missions::MissionTable::for_game(session_.data()->game())
                      .by_number(world->mission().number());
    }
    const std::string instance = *shown_.instance();
    int arrival = 0;
    if (world != nullptr) {
        const retroeng::WorldStart start = world->world().start();
        if (start.instance == instance) {
            arrival = start.arrival;
        }
    }
    seconds = std::clamp(seconds, campaign::GameSession::dt, 120.0f);

    auto run = std::make_unique<Run>();
    run->preview = std::make_unique<PreviewSession>(
        *session_.data(), *session_.doc(), mission ? &*mission : nullptr,
        instance, arrival,
        [this](const retroeng::WorldInstance& i) { return preview_.block(i); },
        std::nullopt, 0.0f,
        [this](int map) { return terrain_.edited_wld(map); });

    Run* const state = run.get();
    run->preview->session().logger = [state](const std::string& line) {
        state->lines.push_back(line);
        retroeng::Log::info("Play-test", line);
    };
    // The fixed ticks of the game's loop, the soldier walking or standing.
    const int forward = run->preview->controls().forward;
    run->walk = walk == PlayTestWalk::Forward && forward >= 0 &&
                        forward < retroeng::TickInput::max_actions
                    ? retroeng::TickInput::bit(forward)
                    : 0;
    run->ticks_left = static_cast<int>(std::ceil(
        seconds * static_cast<float>(campaign::GameSession::ticks_per_second)));

    std::future<McpResult> result = run->done.get_future();
    run_ = std::move(run);
    return result;
}

void McpPlayTest::step() {
    if (!run_) {
        return;
    }
    Run& run = *run_;
    try {
        // A play-test ticks 20 ms a frame, so the editor and other calls go on
        // meanwhile; its answer waits up to the play tool's timeout.
        const auto start = std::chrono::steady_clock::now();
        while (run.ticks_left > 0 && std::chrono::steady_clock::now() - start <
                                         std::chrono::milliseconds(20)) {
            retroeng::TickInput input;
            input.down = run.walk;
            run.preview->tick(input);
            --run.ticks_left;
        }
        if (run.ticks_left > 0) {
            return;
        }

        run.done.set_value(
            McpResult::json(play_report(*run.preview, run.lines)));
        run.answered = true;
    } catch (...) {
        // The game's bug: the agent is answered with it (C# TrySetException).
        try {
            run.done.set_exception(std::current_exception());
            run.answered = true;
        } catch (...) {
            run.answered = true;
        }
    }
    end();
}

void McpPlayTest::end() {
    if (!run_) {
        return;
    }
    std::unique_ptr<Run> run = std::move(run_);
    run->preview.reset();
    if (!run->answered) {
        run->answered = true;
        try {
            run->done.set_exception(std::make_exception_ptr(
                std::runtime_error("Play-test stopped")));
        } catch (...) {
            // The agent's request is already gone.
        }
    }
}

}  // namespace skynet::editor
