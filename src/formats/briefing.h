#pragma once

// Port of SkyNet.Formats/Briefing.cs: a mission briefing NNN.TXT
// (MDMDBRIF.BSA), ported there from the Godot port's briefing.gd. A section
// opens with a header line [XX] and ends at a line starting %%%%; entries are
// split by #### lines; whole bracketed lines are tags, not text; the lines of
// an entry are joined with one space. Header matching is exact and
// case-sensitive; the first matching header wins.

#include <array>
#include <string>
#include <vector>

#include "formats/bytes.h"

namespace skynet::formats {

/// One turn of the [BR] briefing dialogue: the speaker (portrait
/// BRIEF<speaker>.IMG) and the text.
struct BriefingLine {
    int speaker = 0;
    std::string text;

    bool operator==(const BriefingLine& other) const {
        return speaker == other.speaker && text == other.text;
    }
};

class Briefing {
public:
    static constexpr int mission_sections = 5;
    static constexpr int hint_sections = 9;

    static Briefing parse(ByteSpan bytes);

    /// The [EN] objectives paragraph (every text line of the section, joined).
    const std::string& objectives() const { return objectives_; }
    /// The [BR] dialogue; the speaker starts at 3, a [NNN] tag sets it, a
    /// dotted tag ends the dialogue.
    const std::vector<BriefingLine>& lines() const { return lines_; }
    /// The first non-blank entry of [M1]..[M5], "" where absent.
    const std::array<std::string, mission_sections>& missions() const {
        return missions_;
    }
    /// Every entry of [M1]..[M5], blank entries included: the DOS parser
    /// counts each ####-terminated entry into the objective counter, text or
    /// not.
    const std::array<std::vector<std::string>, mission_sections>&
    mission_texts() const {
        return mission_texts_;
    }
    /// The first non-blank entry of [G1]..[G9], "" where absent.
    const std::array<std::string, hint_sections>& hints() const {
        return hints_;
    }
    /// The [TA] asset names, split on spaces.
    const std::vector<std::string>& tactical() const { return tactical_; }
    /// The [NNN] tag opening [EN] (else [BR]) before any text: the briefing
    /// picture; -1 when none.
    int picture() const { return picture_; }

    /// The number of objectives the mission counts: every [M1]..[M5] entry.
    int objective_count() const;

private:
    Briefing() = default;

    std::string objectives_;
    std::vector<BriefingLine> lines_;
    std::array<std::string, mission_sections> missions_{};
    std::array<std::vector<std::string>, mission_sections> mission_texts_;
    std::array<std::string, hint_sections> hints_{};
    std::vector<std::string> tactical_;
    int picture_ = -1;
};

}  // namespace skynet::formats
