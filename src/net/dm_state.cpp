// Port of SkyNet.Game/Net/DmState.cs.

#include "net/dm_state.h"

#include <cctype>
#include <string>

namespace skynet::net {

namespace {

std::string trimmed_lowered(std::string_view text) {
    std::size_t begin = 0;
    std::size_t end = text.size();
    while (begin < end &&
           std::isspace(static_cast<unsigned char>(text[begin])) != 0) {
        ++begin;
    }
    while (end > begin &&
           std::isspace(static_cast<unsigned char>(text[end - 1])) != 0) {
        --end;
    }

    std::string word(text.substr(begin, end - begin));
    for (char& c : word) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return word;
}

}  // namespace

int DmSettings::default_limit(DmGoal goal) {
    switch (goal) {
        case DmGoal::Points:
            return 10000;
        case DmGoal::Kills:
            return 10;
        case DmGoal::Lives:
            return 10;
        default:
            return 5;
    }
}

DmGoal DmSettings::parse_goal(std::string_view word) {
    const std::string text = trimmed_lowered(word);
    if (text == "points") {
        return DmGoal::Points;
    }
    if (text == "lives") {
        return DmGoal::Lives;
    }
    if (text == "time") {
        return DmGoal::Time;
    }
    return DmGoal::Kills;
}

DmSettings DmSettings::from(const formats::NetLevel& level,
                            std::string_view server_name) {
    DmSettings settings;
    settings.server_name = std::string(server_name);
    settings.map = level.map;
    settings.arena = level.name;
    settings.max_players = level.max_players;
    settings.replenish = level.replenish;
    settings.scoring_kill = level.scoring_kill;
    settings.scoring_death = level.scoring_death;
    settings.scoring_hit = level.scoring_hit;
    settings.time_setting = level.time_setting;
    settings.items = level.items;
    settings.goal = parse_goal(level.goal);
    return settings;
}

}  // namespace skynet::net
