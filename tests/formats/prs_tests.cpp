#include "support/test_support.h"

#include <string>

#include "formats/prs_file.h"
#include "formats/transfrm_prs.h"

namespace skynet_tests {

using skynet::formats::ByteSpan;
using skynet::formats::PrsFile;
using skynet::formats::TransfrmPrs;

namespace {

std::vector<std::uint8_t> ascii(std::string_view text) {
    return std::vector<std::uint8_t>(text.begin(), text.end());
}

}  // namespace

TEST_SUITE("prs") {

TEST_CASE("prs: all") {
    // First definition wins; comments, sections and junk are skipped.
    {
        const std::vector<std::uint8_t> bytes = ascii(
            "; comment\r\n[strings]\r\n  PICKUP = PICKED UP A GUN \r\n"
            "PICKUP=SNAGGED A GUN\r\n=nokey\r\nnoequals\r\nEMPTY=\nA = b = c\n");
        const PrsFile p = PrsFile::parse(ByteSpan{bytes});
        CHECK_EQ(std::string("PICKED UP A GUN"), p.text("PICKUP"));
        CHECK(p.keys() ==
              std::vector<std::string>({"PICKUP", "EMPTY", "A"}));
        CHECK_EQ(std::string(""), p.text("EMPTY", "x"));
        CHECK_EQ(std::string("b = c"), p.text("A"));
        CHECK_EQ(std::string("fallback"), p.text("pickup", "fallback"));
    }

    // Text stops at a NUL.
    {
        const std::vector<std::uint8_t> bytes = ascii("A=1\n");
        std::vector<std::uint8_t> with_nul = bytes;
        with_nul.push_back(0);
        const std::vector<std::uint8_t> rest = ascii("B=2\n");
        with_nul.insert(with_nul.end(), rest.begin(), rest.end());
        const PrsFile p = PrsFile::parse(ByteSpan{with_nul});
        CHECK(p.keys() == std::vector<std::string>({"A"}));
    }

    // Bytes past 0x7F are letters, not blanks (CP866 "ПРИВЕТ" of a
    // localized data set).
    {
        const std::vector<std::uint8_t> bytes = ascii(
            "HELLO = \x8F\x90\x88\x82\x85\x92 \r\n");
        const PrsFile p = PrsFile::parse(ByteSpan{bytes});
        CHECK_EQ(std::string("\x8F\x90\x88\x82\x85\x92"), p.text("HELLO"));
    }

    // Sections keep lower-cased frames in order and drop single-frame objects.
    {
        const std::vector<std::uint8_t> bytes = ascii(
            "[object0]\nName = CarHip0a\ntype = 2\nframes = 3\n"
            "frame0 = CARHIP0A\nframe1 = carhip0b\nframe2=carhip0c\n"
            "; c\n[object1]\nname = lone\nframe0 = lone\n"
            "[object2]\nframe0 = a\nframe1 = b\n");
        const TransfrmPrs t = TransfrmPrs::parse(ByteSpan{bytes});
        CHECK_EQ(1u, t.objects().size());
        const auto found = t.objects().find("carhip0a");
        CHECK(found != t.objects().end());
        if (found != t.objects().end()) {
            CHECK(found->second.frames ==
                  std::vector<std::string>({"carhip0a", "carhip0b", "carhip0c"}));
            CHECK_EQ(std::string("2"), found->second.type);
        }
        CHECK(t.stages_of("CARHIP0A") ==
              std::vector<std::string>({"carhip0a", "carhip0b", "carhip0c"}));
        CHECK(t.stages_of("lone").empty());
    }

    // A later section with the same name replaces the earlier.
    {
        const std::vector<std::uint8_t> bytes = ascii(
            "[a]\nname=x\nframe0=1\nframe1=2\n[b]\nname=x\nframe0=3\nframe1=4\n");
        const TransfrmPrs t = TransfrmPrs::parse(ByteSpan{bytes});
        CHECK(t.stages_of("x") == std::vector<std::string>({"3", "4"}));
    }
}

}  // TEST_SUITE

}  // namespace skynet_tests
