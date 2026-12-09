#pragma once

// Port of SkyNet.Game/Campaign/MissionStats.cs: DOS's mission statistics
// (SKYNET.EXE v1.01). The current row's pointer is DAT_000536d0 into a table of
// 16-byte rows {shots, hits, enemies, kills}: SkyNET's 8 at 0x53520, Future
// Shock's 17 at 0x53400 (FUN_00134b95, flag 0x200000 of DAT_00030a50). The
// `enemies` field is static data, the mission's enemy count, never counted at
// run time; the others are zeroed when a mission's play begins (FUN_00134b38,
// which first adds the previous row to the career at 0x53510..0x5351c). Shots:
// +1 per trigger pull or throw; hits: +1 per shot whose impact damages an
// object; kills: +1 per object destroyed. A new game clears the career and the
// row (FUN_00134b00); a mission's start snapshots the career (FUN_00134f77) and
// RESTART MISSION puts it back (FUN_00134fa0).

#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "formats/game_data.h"

namespace skynet::formats {
class PrsFile;
}

namespace skynet::campaign {

struct Pilot;

/// One row of DOS's statistics (16 bytes: shots fired, hits, enemies, kills).
struct StatCounters {
    int shots = 0;
    int hits = 0;
    int enemies = 0;
    int kills = 0;

    /// SHOTS HIT-RATIO: hits * 100 / shots, 0 with no shot, held to 0..100
    /// (0x134ce9).
    int hit_ratio() const;
    /// ENEMIES DESTROYED: kills * 100 / enemies; 100 with no enemy, at least 1
    /// once one is killed, at most 100 (0x134d7a).
    int destroyed() const;

    bool operator==(const StatCounters& other) const {
        return shots == other.shots && hits == other.hits &&
               enemies == other.enemies && kills == other.kills;
    }
    bool operator!=(const StatCounters& other) const {
        return !(*this == other);
    }
    StatCounters operator+(const StatCounters& other) const;
    StatCounters& operator+=(const StatCounters& other);
};

/// What the STATISTICS tab shows: this mission's row (nullopt: STATS ARE NOT
/// YET AVAILABLE) and the career with that row already in it, as DOS adds it
/// for the page.
struct StatSheet {
    std::optional<StatCounters> mission;
    StatCounters career;
};

/// The counters as a save keeps them (format 3): the mission's row (nullopt
/// before the first mission's play began), its row index, the career before it,
/// and the career when it began (what RESTART MISSION goes back to).
struct SavedStats {
    std::optional<StatCounters> mission;
    int row = -1;
    StatCounters career;
    StatCounters career_at_start;

    bool operator==(const SavedStats& other) const {
        return mission == other.mission && row == other.row &&
               career == other.career &&
               career_at_start == other.career_at_start;
    }
    bool operator!=(const SavedStats& other) const {
        return !(*this == other);
    }
};

class MissionStats {
public:
    explicit MissionStats(formats::GameKind game);

    /// Enemies per SkyNET mission (0x53520 +8, stride 16; assets/tables
    /// mission_enemies).
    static const std::vector<int>& enemies_sky_net();
    /// Enemies per Future Shock mission (0x53400 +8, stride 16).
    static const std::vector<int>& enemies_future_shock();

    /// The career before the current mission (0x53510..0x5351c).
    const StatCounters& career() const noexcept { return career_; }
    /// The career when the current mission began (0x535a0).
    const StatCounters& career_at_start() const noexcept {
        return career_at_start_;
    }
    /// The current mission's row, nullopt before any mission's play began.
    std::optional<StatCounters> mission() const {
        return active_ ? std::optional<StatCounters>(row_) : std::nullopt;
    }
    /// The current row's index in the table, -1 none.
    int row() const noexcept { return row_index_; }
    /// The page as it stands: the row and the career with the row in it.
    StatSheet sheet() const;

    /// A new game (FUN_00134b00): no career, no row.
    void new_game();
    /// Play begins on the mission in table row `row` (FUN_00134b38).
    void begin(int row, bool restart);
    /// No mission (a loose map): no row; the career stays.
    void leave();
    void shot();
    void hit();
    void kill();

    SavedStats save() const;
    void restore(const SavedStats& s);

    /// The page's header (STRINGS.PRS Stat_Header, its #N the player's name,
    /// Pilot::expand) or, with no row, Stat_NotAvail.
    static std::string header(const std::optional<StatSheet>& sheet,
                              const formats::PrsFile* strings,
                              const Pilot* pilot = nullptr);

    /// The four rows DOS prints (mission's two, then the career's two); none
    /// with no row.
    static std::vector<std::pair<std::string, std::string>> rows(
        const std::optional<StatSheet>& sheet, const formats::PrsFile* strings);

    /// Three digits, zero-filled, and '%' (FUN_00146b00 with 3 digits).
    static std::string percent(int value);

private:
    const std::vector<int>* enemies_ = nullptr;
    StatCounters career_;
    StatCounters career_at_start_;
    StatCounters row_;
    bool active_ = false;
    int row_index_ = -1;
};

}  // namespace skynet::campaign
