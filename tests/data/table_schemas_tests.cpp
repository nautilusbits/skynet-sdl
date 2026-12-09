#include "support/test_support.h"

#include <cstddef>
#include <string>

#include "retroeng/core/json.h"
#include "data/game_tables.h"
#include "data/table_rows.h"
#include "data/table_schemas.h"

namespace skynet_tests {

using retroeng::JsonItem;
using namespace skynet::data;

namespace {

/// Writes a table read from the embedded copy and reads it back: the header and
/// the rows must survive the round trip.
template <typename T>
void roundtrip(const char* name, const TableSchema<T>& schema) {
    const TableFile<T> file = GameTables::load(name, schema, nullptr);
    CHECK_EQ(std::string(name), file.table);
    CHECK(!file.source.empty());
    CHECK(!file.tool.empty());

    const std::string text = schema.write(file).to_string();
    const TableFile<T> again = schema.read(JsonItem::parse(text));
    CHECK_EQ(file.table, again.table);
    CHECK_EQ(file.address, again.address);
    CHECK_EQ(file.source, again.source);
    CHECK_EQ(file.source_md5, again.source_md5);
    CHECK_EQ(file.tool, again.tool);
    CHECK(again.rows == file.rows);
}

void every_shipped_table_round_trips() {
    roundtrip(table_names::enemy_types, table_schemas::enemy_types());
    roundtrip(table_names::ais_ops, table_schemas::ais_ops());
    roundtrip(table_names::ais_anims, table_schemas::ais_anims());
    roundtrip(table_names::ammo, table_schemas::ammo());
    roundtrip(table_names::weapons, table_schemas::weapons());
    roundtrip(table_names::pools, table_schemas::pools());
    roundtrip(table_names::start_lists, table_schemas::start_lists());
    roundtrip(table_names::pieces, table_schemas::pieces());
    roundtrip(table_names::destruction, table_schemas::destruction());
    roundtrip(table_names::drop_lists, table_schemas::drop_lists());
    roundtrip(table_names::locations, table_schemas::locations());
    roundtrip(table_names::mission_enemies,
              table_schemas::mission_enemies());
}

void numbers_use_the_shortest_round_trip_text() {
    CHECK_EQ(std::string("0"), table_schemas::format_number(0.0));
    CHECK_EQ(std::string("0.25"), table_schemas::format_number(0.25));
    CHECK_EQ(std::string("2"), table_schemas::format_number(2.0));
    CHECK_EQ(std::string("1E+20"), table_schemas::format_number(1e20));

    const JsonItem value = table_schemas::number(0.1);
    CHECK_EQ(std::string("0.1"), value.number_text());
    CHECK(value.as_double() == 0.1);
}

JsonItem table_with_rows(const std::string& rows) {
    return JsonItem::parse(
        R"({"table":"t","address":"","source":"","sourceMd5":"","tool":"","rows":)" +
        rows + "}");
}

void a_bad_value_is_refused() {
    // The difficulty names are the only ones the game knows.
    const JsonItem bad_level = table_with_rows(
        R"([{"level":"insane","enemyFire":1,"damageToEnemy":1,"damageToPlayer":1,"armourRegen":1}])");
    CHECK_THROWS(table_schemas::difficulty().read(bad_level));

    // A sample's gain may not exceed 2; its pitch stays in 0.25..4.
    const JsonItem bad_volume = table_with_rows(
        R"([{"sample":"EXPLO1","volume":3,"range":0,"pitch":1,"priority":0,"loop":true}])");
    CHECK_THROWS(table_schemas::sounds().read(bad_volume));
    const JsonItem bad_pitch = table_with_rows(
        R"([{"sample":"EXPLO1","volume":1,"range":0,"pitch":8,"priority":0,"loop":true}])");
    CHECK_THROWS(table_schemas::sounds().read(bad_pitch));
}

void a_valid_optional_table_round_trips() {
    const JsonItem difficulty = table_with_rows(
        R"([{"level":"low","enemyFire":0.5,"damageToEnemy":1.25,"damageToPlayer":2,"armourRegen":0}])");
    const TableFile<std::vector<DifficultyRow>> file =
        table_schemas::difficulty().read(difficulty);
    CHECK_EQ(std::size_t(1), file.rows.size());
    CHECK_EQ(std::string("low"), file.rows[0].level);
    CHECK(file.rows[0].enemy_fire == 0.5);

    const std::string text =
        table_schemas::difficulty().write(file).to_string();
    const TableFile<std::vector<DifficultyRow>> again =
        table_schemas::difficulty().read(JsonItem::parse(text));
    CHECK(again.rows == file.rows);
}

void sounds_key_their_sample_names() {
    CHECK_EQ(std::string("EXPLO1"),
             SoundEventRow::key_of("sounds/explo1.raw"));
    CHECK_EQ(std::string("STEP"), SoundEventRow::key_of("step.WAV"));
    const SoundEventRow row = SoundEventRow::make_default("EXPLO1");
    CHECK(row.sample == "EXPLO1");
    CHECK(row.volume == 1.0);
    CHECK(row.range == 0.0);
    CHECK(row.pitch == 1.0);
    CHECK_EQ(0, row.priority);
    CHECK(row.loop);
}

}  // namespace

TEST_SUITE("table_schemas") {

TEST_CASE("table_schemas: every shipped table round trips") {
    every_shipped_table_round_trips();
}

TEST_CASE("table_schemas: numbers use the shortest round trip text") {
    numbers_use_the_shortest_round_trip_text();
}

TEST_CASE("table_schemas: a bad value is refused") {
    a_bad_value_is_refused();
}

TEST_CASE("table_schemas: a valid optional table round trips") {
    a_valid_optional_table_round_trips();
}

TEST_CASE("table_schemas: sounds key their sample names") {
    sounds_key_their_sample_names();
}

}  // TEST_SUITE

}  // namespace skynet_tests
