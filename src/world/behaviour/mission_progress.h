#pragma once

// Port of SkyNet.Game/Behaviour/MissionProgress.cs: the objective counter of
// one mission (docs/game-logic/objectives.md). It starts at the number of
// ####-terminated [M1]..[M5] entries of the start map's briefing, blank entries
// included, and belongs to the mission, not the map: every level of the mission
// shares one. Objective acts 0x26+n take one off and show the next entry of
// section [M(n+1)].

#include <array>
#include <memory>
#include <string>
#include <vector>

#include "formats/briefing.h"

namespace skynet::formats {
class GameData;
}  // namespace skynet::formats

namespace skynet::behaviour {

/// What a save keeps of the counter: what is left, the end flags and each
/// section's next entry.
struct ProgressSnapshot {
    int left = 0;
    bool complete = false;
    bool failed = false;
    std::vector<int> cursor;

    bool operator==(const ProgressSnapshot& other) const {
        return left == other.left && complete == other.complete &&
               failed == other.failed && cursor == other.cursor;
    }
};

class MissionProgress {
public:
    using Cursor = std::array<int, formats::Briefing::mission_sections>;

    /// `total` objectives; `briefing` (which must outlive the counter) supplies
    /// the texts.
    explicit MissionProgress(
        int total,
        std::shared_ptr<const formats::Briefing> briefing = nullptr);

    /// The same, keeping `briefing` by pointer only.
    MissionProgress(int total, const formats::Briefing& briefing);

    /// The counter from a briefing (Briefing::objective_count()).
    static MissionProgress from(const formats::Briefing& briefing);

    /// The counter of the mission starting on MAP.`start_map`, from its
    /// briefing NNN.TXT in MDMDBRIF.BSA; 0 objectives when there is none. The
    /// parsed briefing is owned by the counter.
    static MissionProgress load(const formats::GameData& data, int start_map);

    int total() const { return total_; }
    /// The counter: objectives still to do.
    int left() const { return left_; }
    bool complete() const { return complete_; }
    bool failed() const { return failed_; }

    /// One objective of section `index` done; returns that section's next entry
    /// ("" when none). Once the counter is spent the act does nothing at all.
    std::string take(int index);

    /// The text of hint [G`index`+1], "" when unknown.
    std::string hint_text(int index) const;

    void fail() { failed_ = true; }

    /// The counter as it stands (a save).
    ProgressSnapshot snapshot() const;

    /// Puts a snapshot back (the total and the briefing are the mission's own).
    void restore(const ProgressSnapshot& snapshot);

    /// Back to the mission start (RESTART MISSION).
    void reset();

private:
    /// The briefing when the counter loaded it; `briefing_` points into it.
    std::shared_ptr<const formats::Briefing> owned_;
    /// The briefing in use: `owned_.get()` or the caller's.
    const formats::Briefing* briefing_ = nullptr;
    int total_ = 0;
    int left_ = 0;
    bool complete_ = false;
    bool failed_ = false;
    Cursor cursor_{};
};

}  // namespace skynet::behaviour
