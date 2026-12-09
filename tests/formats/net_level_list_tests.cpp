#include "support/test_support.h"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "formats/net_level_list.h"

namespace skynet_tests {

using skynet::formats::ByteSpan;
using skynet::formats::NetLevel;
using skynet::formats::NetLevelList;

namespace {

const char* k_sample =
    ";# netlevel.prs\r\n"
    "[level0]\r\n"
    "name            = Highway/City       ; Description\r\n"
    "map             = 605                ; Map number\r\n"
    "maxplayers      = 0\r\n"
    "timesetting\t= night\r\n"
    "goal            = kills\r\n"
    "scoring_kill    = 500\r\n"
    "scoring_death   = 400\r\n"
    "scoring_hit     = 100\r\n"
    "jeeps           = 3\r\n"
    "bullets         = 5\r\n"
    "rockets         = 3\r\n"
    "replenish       = yes\r\n"
    "\r\n"
    "[level1]\r\n"
    "name = Sewer\r\n"
    "map = 609\r\n"
    "maxplayers = 4\r\n"
    "timesetting = morning\r\n"
    "replenish = no\r\n";

ByteSpan span(const std::string& text) {
    return ByteSpan{reinterpret_cast<const std::uint8_t*>(text.data()),
                    text.size()};
}

void sections_keys_and_comments() {
    const std::vector<NetLevel> levels =
        NetLevelList::parse(span(k_sample));
    CHECK_EQ(2u, levels.size());
    if (levels.size() != 2) {
        return;
    }

    const NetLevel& a = levels[0];
    CHECK_EQ(std::string("Highway/City"), a.name);
    CHECK_EQ(605, a.map);
    CHECK_EQ(std::string("MAP.605"), a.map_name());
    CHECK_EQ(std::string("night"), a.time_setting);
    CHECK_EQ(std::string("kills"), a.goal);
    CHECK_EQ(500, a.scoring_kill);
    CHECK_EQ(400, a.scoring_death);
    CHECK_EQ(100, a.scoring_hit);
    CHECK_EQ(3, a.count("jeeps"));
    CHECK_EQ(5, a.count("bullets"));
    // A key the section leaves out: the Godot port's 4.
    CHECK_EQ(4, a.count("lasers"));
    CHECK(a.replenish);

    const NetLevel& b = levels[1];
    CHECK_EQ(std::string("Sewer"), b.name);
    CHECK_EQ(609, b.map);
    CHECK_EQ(4, b.max_players);
    CHECK_EQ(std::string("morning"), b.time_setting);
    CHECK(!b.replenish);
}

void map_names_and_fallbacks() {
    CHECK_EQ(605, *NetLevelList::parse_map_name("MAP.605"));
    CHECK_EQ(605, *NetLevelList::parse_map_name("map.605"));
    CHECK_EQ(601, *NetLevelList::parse_map_name("601"));
    CHECK(!NetLevelList::parse_map_name("MAP.x").has_value());
    CHECK(!NetLevelList::parse_map_name("-5").has_value());
    CHECK_EQ(10u, NetLevelList::built_in().size());
    CHECK_EQ(std::string("MAP.777"),
             NetLevelList::for_map({}, 777).name);
}

}  // namespace

TEST_SUITE("net_level_list") {

TEST_CASE("net_level_list: sections keys and comments") {
    sections_keys_and_comments();
}

TEST_CASE("net_level_list: map names and fallbacks") {
    map_names_and_fallbacks();
}

}  // TEST_SUITE

}  // namespace skynet_tests
