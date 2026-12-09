// The Place panel's descriptions (prop_info.json, shipped) and the user's
// notes (notes.json beside the preferences): read, merged (a note wins),
// written whole through a temporary file; a broken file reads as empty.

#include "support/test_support.h"

#include <filesystem>
#include <string>

#include "editor/place_info.h"
#include "editor/place_palette.h"
#include "retroeng/core/file_io.h"

namespace skynet_tests {
namespace {

using skynet::editor::PlaceInfo;
using skynet::editor::PlaceItem;
using skynet::editor::PlaceKind;

PlaceItem prop(const std::string& label) {
    return PlaceItem{PlaceKind::Prop, label, {{"variant", 1}, {"nameIndex", 3}},
                     std::nullopt};
}

PlaceItem robot(int type) {
    return PlaceItem{PlaceKind::Robot, "037 ENDOSKEL  (walk, hp 300)",
                     {{"variant", 3}, {"enemy", type}}, std::nullopt};
}

PlaceItem pickup(int bank, int record) {
    return PlaceItem{PlaceKind::Pickup, "AMMO  (200/5)",
                     {{"variant", 3}, {"sprite", bank << 7 | record}},
                     std::nullopt};
}

std::string path_in(const std::filesystem::path& dir, const char* name) {
    return (dir / name).u8string();
}

constexpr const char* descriptions = R"({
  "props": { "CAR01": "burnt-out car, blocks the road", "CRATE": "" },
  "robots": { "37": "endoskeleton, walks and fires" },
  "pickups": { "200/5": "ammo clip" }
})";

}  // namespace

TEST_SUITE("place_info") {

TEST_CASE("place_info: keys by kind") {
    CHECK(PlaceInfo::key_of(prop("CAR01  (hp 50, act 27)"))->key == "CAR01");
    CHECK(PlaceInfo::key_of(prop("car01"))->section == "props");
    CHECK(PlaceInfo::key_of(robot(37))->key == "37");
    CHECK(PlaceInfo::key_of(robot(37))->section == "robots");
    CHECK(PlaceInfo::key_of(pickup(200, 5))->key == "200/5");

    // A model new to the map: its name, not the label's note.
    PlaceItem added = prop("BARREL  (new to the map)");
    added.name = "barrel";
    CHECK(PlaceInfo::key_of(added)->key == "BARREL");
}

TEST_CASE("place_info: the name column drops the label's brackets") {
    CHECK(PlaceInfo::name_of(prop("CAR01  (hp 50, act 27)")) == "CAR01");
    CHECK(PlaceInfo::name_of(prop("Light 200")) == "Light 200");
}

TEST_CASE("place_info: descriptions read, a note overrides") {
    const auto dir = unique_temp_dir("place_info");
    retroeng::write_text_file(path_in(dir, "prop_info.json"), descriptions);

    PlaceInfo info;
    info.load(path_in(dir, "prop_info.json"), path_in(dir, "notes.json"));
    CHECK(info.description(prop("CAR01")) == "burnt-out car, blocks the road");
    CHECK(info.shown(robot(37)) == "endoskeleton, walks and fires");
    CHECK(info.shown(prop("CRATE")).empty());
    CHECK(info.shown(prop("NOPE")).empty());

    CHECK(info.set_note(prop("CAR01"), "my car"));
    CHECK(info.shown(prop("CAR01")) == "my car");
    CHECK(info.description(prop("CAR01")) == "burnt-out car, blocks the road");

    // An empty note removes it: the description shows again.
    CHECK(info.set_note(prop("CAR01"), ""));
    CHECK(info.shown(prop("CAR01")) == "burnt-out car, blocks the road");
}

TEST_CASE("place_info: notes saved and read back, no temporary left") {
    const auto dir = unique_temp_dir("place_info");
    const std::string notes = path_in(dir, "notes.json");
    {
        PlaceInfo info;
        info.load(std::nullopt, notes);
        CHECK(info.set_note(pickup(200, 5), "spare clip \"quoted\""));
        CHECK(info.set_note(robot(37), "boss"));
    }
    PlaceInfo again;
    again.load(std::nullopt, notes);
    CHECK(again.note(pickup(200, 5)) == "spare clip \"quoted\"");
    CHECK(again.shown(robot(37)) == "boss");

    int files = 0;
    for (const auto& entry : std::filesystem::directory_iterator(dir)) {
        (void)entry;
        ++files;
    }
    CHECK(files == 1);
}

TEST_CASE("place_info: bad JSON reads as empty") {
    const auto dir = unique_temp_dir("place_info");
    retroeng::write_text_file(path_in(dir, "prop_info.json"), "{ \"props\": [");
    retroeng::write_text_file(path_in(dir, "notes.json"),
                              "{ \"props\": { \"CAR01\": 5 }, \"robots\": 3 }");

    PlaceInfo info;
    info.load(path_in(dir, "prop_info.json"), path_in(dir, "notes.json"));
    CHECK(info.shown(prop("CAR01")).empty());
    CHECK(info.shown(robot(37)).empty());

    CHECK(PlaceInfo::parse("not json").empty());
    CHECK(PlaceInfo::parse("[1, 2]").empty());
    CHECK(PlaceInfo::read(path_in(dir, "missing.json")).empty());
}

TEST_CASE("place_info: the filter matches label, description and note") {
    const auto dir = unique_temp_dir("place_info");
    retroeng::write_text_file(path_in(dir, "prop_info.json"), descriptions);

    PlaceInfo info;
    info.load(path_in(dir, "prop_info.json"), std::nullopt);
    CHECK(info.matches(prop("CAR01"), ""));
    CHECK(info.matches(prop("CAR01"), "car0"));
    CHECK(info.matches(prop("CAR01"), "BURNT"));
    CHECK(info.matches(robot(37), "Walks"));
    CHECK_FALSE(info.matches(robot(37), "car"));

    CHECK(info.set_note(robot(37), "Boss of the CAR park"));
    CHECK(info.matches(robot(37), "car"));
}

TEST_CASE("place_info: broken notes kept aside, never overwritten") {
    const auto dir = unique_temp_dir("place_info");
    const std::string notes = path_in(dir, "notes.json");
    const std::string broken = "{ \"props\": { \"CAR01\": \"my lost";
    retroeng::write_text_file(notes, broken);

    PlaceInfo info;
    info.load(std::nullopt, notes);
    CHECK(info.set_note(robot(37), "boss"));

    // The user's file moved to notes.json.bad as it was; the new note saved.
    CHECK(retroeng::read_text_file(notes + ".bad") == broken);
    PlaceInfo again;
    again.load(std::nullopt, notes);
    CHECK(again.note(robot(37)) == "boss");
}

TEST_CASE("place_info: no notes file, notes kept for the run only") {
    PlaceInfo info;
    info.load(std::nullopt, std::nullopt);
    CHECK(info.set_note(prop("CAR01"), "temp"));
    CHECK(info.shown(prop("CAR01")) == "temp");
}

}  // TEST_SUITE
}  // namespace skynet_tests
