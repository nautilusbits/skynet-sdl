#include "assets/missions/mission_table.h"

#include <utility>
#include <vector>

#include "assets/missions/mod_missions.h"

namespace skynet::missions {

const MissionTable& MissionTable::sky_net() {
    // The VID names: the row's +0x1B and +0x43 strings (SKYNET.EXE v1.01,
    // docs/game-logic/fmv-sequences.md).
    static const MissionTable table({
        {1, 210, PlayerMode::Foot, "SEQ10", std::nullopt},
        {2, 220, PlayerMode::Jeep, "SEQ20", "1STSCENE"},
        {3, 230, PlayerMode::Foot, "SEQ30", "SEQ30A"},
        {4, 240, PlayerMode::Foot, "SEQ40", "SUBSINK"},
        {5, 252, PlayerMode::Foot, "SEQ50", std::nullopt},
        {6, 260, PlayerMode::Jeep, "SEQ60", "SC2FINL"},
        {7, 270, PlayerMode::Hk, "SEQ70", std::nullopt},
        {8, 280, PlayerMode::Foot, "SEQ80", "SCENE3"},
    });
    return table;
}

const MissionTable& MissionTable::future_shock() {
    static const MissionTable table({
        {1, 10, PlayerMode::Foot},   {2, 20, PlayerMode::Jeep},
        {3, 30, PlayerMode::Foot},   {5, 50, PlayerMode::Foot},
        {6, 60, PlayerMode::Hk},     {7, 70, PlayerMode::Foot},
        {9, 90, PlayerMode::Foot},   {10, 100, PlayerMode::Jeep},
        {11, 110, PlayerMode::Hk},   {12, 120, PlayerMode::Hk},
        {13, 130, PlayerMode::Foot}, {14, 140, PlayerMode::Foot},
        {15, 150, PlayerMode::Foot}, {16, 160, PlayerMode::Hk},
        {17, 170, PlayerMode::Jeep}, {18, 180, PlayerMode::Foot},
        {19, 190, PlayerMode::Foot},
    });
    return table;
}

const MissionTable& MissionTable::for_game(formats::GameKind game) {
    return game == formats::GameKind::FutureShock ? future_shock() : sky_net();
}

MissionTable MissionTable::playable(formats::GameKind game) {
    std::vector<Mission> rows = for_game(game).missions_;
    for (const Mission& added : missions::ModMissions::for_game(game)) {
        rows.push_back(added);
    }
    return MissionTable(std::move(rows));
}

MissionTable::MissionTable(std::vector<Mission> missions)
    : missions_(std::move(missions)) {}

std::optional<Mission> MissionTable::by_number(int number) const {
    for (const Mission& mission : missions_) {
        if (mission.number == number) {
            return mission;
        }
    }
    return std::nullopt;
}

int MissionTable::index_of(const Mission& mission) const {
    for (std::size_t i = 0; i < missions_.size(); ++i) {
        if (missions_[i].number == mission.number) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

std::optional<Mission> MissionTable::starting_on(int map) const {
    for (const Mission& mission : missions_) {
        if (mission.start_map == map) {
            return mission;
        }
    }
    return std::nullopt;
}

std::optional<Mission> MissionTable::for_map(int map) const {
    if (const auto exact = starting_on(map)) {
        return exact;
    }
    for (const Mission& mission : missions_) {
        if (mission.start_map / 10 == map / 10) {
            return mission;
        }
    }
    return std::nullopt;
}

std::optional<Mission> MissionTable::after(const Mission& mission) const {
    for (std::size_t i = 0; i + 1 < missions_.size(); ++i) {
        if (missions_[i].number == mission.number) {
            return missions_[i + 1];
        }
    }
    return std::nullopt;
}

}  // namespace skynet::missions
