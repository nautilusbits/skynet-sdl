#include "support/test_support.h"

#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "formats/briefing.h"

namespace skynet_tests {

using skynet::formats::Briefing;
using skynet::formats::BriefingLine;
using skynet::formats::ByteSpan;

namespace {

ByteSpan span(const std::string& text) {
    return ByteSpan{reinterpret_cast<const std::uint8_t*>(text.data()),
                    text.size()};
}

const char* k_sample =
    "[EN]\r\n[009]\r\nDestroy the base.\r\nGet out.\r\n####\r\n%%%%\r\n"
    "[BR]\r\n[v00012]\r\n[001]\r\nHello there.\r\n####\r\nSecond line\r\n"
    "wrapped.\r\n####\r\n[002]\r\nReply.\r\n####\r\n[000.102.3]\r\n"
    "ignored\r\n####\r\n%%%%\r\n"
    "[M1]\r\n####\r\n####\r\nCamp defenses destroyed\r\n####\r\n%%%%\r\n"
    "[M3]\r\nThird\r\n####\r\nTrailing\r\n%%%%\r\n"
    "[G2]\r\n####\r\nHint two\r\n####\r\n%%%%\r\n"
    "[TA]\r\ntachkftr tacscout\r\n####\r\ntacdrone\r\n%%%%\r\n";

void sections_entries_tags_and_blank_mission_entries() {
    const Briefing b = Briefing::parse(span(k_sample));

    CHECK_EQ(std::string("Destroy the base. Get out."), b.objectives());
    CHECK_EQ(9, b.picture());

    const std::vector<BriefingLine> expected_lines = {
        {1, "Hello there."}, {1, "Second line wrapped."}, {2, "Reply."}};
    CHECK_EQ(expected_lines, b.lines());

    // Blank [M1] entries are kept: three objectives, the line shows at the
    // last one.
    CHECK_EQ((std::vector<std::string>{"", "", "Camp defenses destroyed"}),
             b.mission_texts()[0]);
    CHECK(b.mission_texts()[1].empty());
    CHECK_EQ((std::vector<std::string>{"Third", "Trailing"}),
             b.mission_texts()[2]);
    CHECK_EQ(5, b.objective_count());
    CHECK_EQ((std::array<std::string, 5>{"Camp defenses destroyed", "",
                                         "Third", "", ""}),
             b.missions());
    CHECK_EQ(std::string("Hint two"), b.hints()[1]);
    CHECK_EQ(static_cast<std::size_t>(Briefing::hint_sections),
             b.hints().size());
    CHECK_EQ((std::vector<std::string>{"tachkftr", "tacscout", "tacdrone"}),
             b.tactical());
}

void no_picture_when_text_comes_first_and_default_speaker_is_3() {
    const Briefing b =
        Briefing::parse(span("[BR]\nHi\n####\n%%%%\n[EN]\ntext\n[007]\n%%%%\n"));
    CHECK_EQ(-1, b.picture());
    const std::vector<BriefingLine> expected = {{3, "Hi"}};
    CHECK_EQ(expected, b.lines());
    CHECK_EQ(std::string("text"), b.objectives());
    CHECK_EQ(0, b.objective_count());
}

}  // namespace

TEST_SUITE("briefing") {

TEST_CASE("briefing: sections entries tags and blank mission entries") {
    sections_entries_tags_and_blank_mission_entries();
}

TEST_CASE("briefing: no picture when text comes first and default speaker is 3") {
    no_picture_when_text_comes_first_and_default_speaker_is_3();
}

}  // TEST_SUITE

}  // namespace skynet_tests
