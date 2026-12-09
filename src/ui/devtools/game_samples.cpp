#include "ui/devtools/game_samples.h"

#include <memory>

#include "gameplay/campaign/game_session.h"
#include "gameplay/player/player_controller.h"
#include "gameplay/weapons/weapon_system.h"
#include "world/missions/torpedo_ride.h"

namespace skynet::devtools {

namespace {

using campaign::GameSession;
using campaign::SessionPhase;

constexpr float degrees = 57.295779513082320876f;

const char* phase_name(SessionPhase phase) {
    switch (phase) {
        case SessionPhase::Playing:
            return "Playing";
        case SessionPhase::Complete:
            return "Complete";
        case SessionPhase::Failed:
            return "Failed";
        case SessionPhase::CampaignOver:
            return "CampaignOver";
    }
    return "";
}

}  // namespace

PlayerSample GameSamples::player(GameSession& session) {
    PlayerSample player;
    player.map = session.map_number();
    player.mission = session.mission() ? session.mission()->number : 0;
    player.phase = phase_name(session.phase());
    player.feet = session.player().position;
    player.yaw_degrees = session.player().yaw * degrees;
    player.pitch_degrees = session.player().pitch * degrees;
    player.noclip = session.player().noclip;
    player.vehicle = ride(session);
    player.health = session.soldier().health;
    player.armour = session.soldier().armour;
    return player;
}

std::string GameSamples::ride(GameSession& session) {
    if (session.weapons().rocket_eye()) {
        return "on foot, riding a rocket";
    }

    const missions::TorpedoRide* torpedo = session.torpedo();
    return torpedo != nullptr && torpedo->riding() ? "torpedo ride" : "on foot";
}

RobotSample GameSamples::robots(GameSession& session) {
    RobotSample robots;
    if (const enemies::Robots* fleet = session.robots()) {
        for (const std::unique_ptr<enemies::Enemy>& enemy : fleet->all()) {
            if (enemy->dead()) {
                ++robots.dead;
            } else if (enemy->hidden()) {
                ++robots.waiting;
            } else {
                ++robots.alive;
            }
        }
    }
    if (const behaviour::LevelBehaviour* behaviour = session.behaviour()) {
        for (const auto& entry : behaviour->paths().all()) {
            const behaviour::PathVehicle& vehicle = entry.second;
            if (vehicle.started() && !vehicle.finished() && !vehicle.dead()) {
                ++robots.path_moving;
            }
            if (vehicle.finished()) {
                ++robots.path_finished;
            }
        }
        robots.path_total = behaviour->paths().count();
    }
    return robots;
}

}  // namespace skynet::devtools
