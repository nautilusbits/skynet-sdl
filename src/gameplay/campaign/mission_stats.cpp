// Port of SkyNet.Game/Campaign/MissionStats.cs.

#include "gameplay/campaign/mission_stats.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <memory>
#include <string>
#include <string_view>

#include "data/game_tables.h"
#include "formats/prs_file.h"
#include "gameplay/campaign/pilot.h"

namespace skynet::campaign {

namespace {

std::string trimmed(std::string_view text) {
    std::size_t first = 0;
    std::size_t last = text.size();
    while (first < last && std::isspace(static_cast<unsigned char>(text[first]))) {
        ++first;
    }
    while (last > first &&
           std::isspace(static_cast<unsigned char>(text[last - 1]))) {
        --last;
    }
    return std::string(text.substr(first, last - first));
}

std::string string_of(const formats::PrsFile* strings, const char* key,
                      const char* fallback) {
    return strings != nullptr ? strings->text(key, fallback) : fallback;
}

}  // namespace

int StatCounters::hit_ratio() const {
    if (shots == 0) {
        return 0;
    }
    // Clamped as 64 bits: a corrupt save's counts must not wrap the int.
    const long long ratio = static_cast<long long>(hits) * 100 / shots;
    return static_cast<int>(std::clamp(ratio, 0LL, 100LL));
}

int StatCounters::destroyed() const {
    if (enemies == 0) {
        return 100;
    }
    const long long ratio = static_cast<long long>(kills) * 100 / enemies;
    return static_cast<int>(std::clamp(ratio, kills > 0 ? 1LL : 0LL, 100LL));
}

StatCounters StatCounters::operator+(const StatCounters& other) const {
    StatCounters sum;
    sum.shots = shots + other.shots;
    sum.hits = hits + other.hits;
    sum.enemies = enemies + other.enemies;
    sum.kills = kills + other.kills;
    return sum;
}

StatCounters& StatCounters::operator+=(const StatCounters& other) {
    shots += other.shots;
    hits += other.hits;
    enemies += other.enemies;
    kills += other.kills;
    return *this;
}

MissionStats::MissionStats(formats::GameKind game)
    : enemies_(game == formats::GameKind::FutureShock ? &enemies_future_shock()
                                                      : &enemies_sky_net()) {}

const std::vector<int>& MissionStats::enemies_sky_net() {
    static const std::vector<int> copy =
        data::GameTables::mission_enemies()->sky_net;
    return copy;
}

const std::vector<int>& MissionStats::enemies_future_shock() {
    static const std::vector<int> copy =
        data::GameTables::mission_enemies()->future_shock;
    return copy;
}

StatSheet MissionStats::sheet() const {
    StatSheet s;
    s.mission = mission();
    s.career = career_ + s.mission.value_or(StatCounters{});
    return s;
}

void MissionStats::new_game() {
    career_ = StatCounters{};
    career_at_start_ = StatCounters{};
    row_ = StatCounters{};
    active_ = false;
    row_index_ = -1;
}

void MissionStats::begin(int row, bool restart) {
    if (restart) {
        career_ = career_at_start_;
    } else if (active_) {
        career_ += row_;
    }

    career_at_start_ = career_;
    row_index_ = row;
    row_ = StatCounters{};
    row_.enemies = row >= 0 && row < static_cast<int>(enemies_->size())
                       ? (*enemies_)[static_cast<std::size_t>(row)]
                       : 0;
    active_ = row >= 0;
}

void MissionStats::leave() {
    if (active_) {
        career_ += row_;
    }

    career_at_start_ = career_;
    active_ = false;
    row_ = StatCounters{};
    row_index_ = -1;
}

void MissionStats::shot() {
    if (active_) {
        ++row_.shots;
    }
}

void MissionStats::hit() {
    if (active_) {
        ++row_.hits;
    }
}

void MissionStats::kill() {
    if (active_) {
        ++row_.kills;
    }
}

SavedStats MissionStats::save() const {
    SavedStats s;
    s.mission = mission();
    s.row = row_index_;
    s.career = career_;
    s.career_at_start = career_at_start_;
    return s;
}

void MissionStats::restore(const SavedStats& s) {
    career_ = s.career;
    career_at_start_ = s.career_at_start;
    active_ = s.mission.has_value();
    row_ = s.mission.value_or(StatCounters{});
    row_index_ = active_ ? s.row : -1;
}

std::string MissionStats::header(const std::optional<StatSheet>& sheet,
                                 const formats::PrsFile* strings,
                                 const Pilot* pilot) {
    if (!sheet || !sheet->mission) {
        return string_of(strings, "Stat_NotAvail",
                         "STATS ARE NOT YET AVAILABLE.");
    }

    const std::string text =
        string_of(strings, "Stat_Header", "#N HERE ARE YOUR STATS:");
    return trimmed((pilot != nullptr ? *pilot : Pilot::none()).expand(text));
}

std::vector<std::pair<std::string, std::string>> MissionStats::rows(
    const std::optional<StatSheet>& sheet, const formats::PrsFile* strings) {
    std::vector<std::pair<std::string, std::string>> out;
    if (!sheet || !sheet->mission) {
        return out;
    }

    const StatCounters& m = *sheet->mission;
    const StatCounters& career = sheet->career;
    out.emplace_back(string_of(strings, "Stat_Shots", "SHOTS HIT-RATIO:"),
                     percent(m.hit_ratio()));
    out.emplace_back(string_of(strings, "Stat_Enem", "ENEMIES DESTROYED:"),
                     percent(m.destroyed()));
    out.emplace_back(string_of(strings, "Stat_TShots", "HIT-RATIO TOTAL:"),
                     percent(career.hit_ratio()));
    out.emplace_back(string_of(strings, "Stat_TEnem", "ENEMIES TOTAL:"),
                     percent(career.destroyed()));
    return out;
}

std::string MissionStats::percent(int value) {
    char buffer[16];
    std::snprintf(buffer, sizeof(buffer), "%03d%%", value);
    return buffer;
}

}  // namespace skynet::campaign
