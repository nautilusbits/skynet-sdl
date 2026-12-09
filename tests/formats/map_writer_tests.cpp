#include "support/test_support.h"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "formats/map_file.h"
#include "formats/map_writer.h"

namespace skynet_tests {

using skynet::formats::MapEntity;
using skynet::formats::MapEntityVariant;
using skynet::formats::MapFile;
using skynet::formats::MapRecord;
using skynet::formats::MapSetting;
using skynet::formats::MapWriter;

namespace {

MapRecord mesh(int x, int y, int z) {
    MapRecord record;
    record.variant = MapEntityVariant::Mesh;
    record.x = x;
    record.y = y;
    record.z = z;
    return record;
}

MapRecord sprite(int x, int y, int z) {
    MapRecord record;
    record.variant = MapEntityVariant::Sprite;
    record.x = x;
    record.y = y;
    record.z = z;
    return record;
}

MapRecord light(int x, int y, int z) {
    MapRecord record;
    record.variant = MapEntityVariant::Light;
    record.x = x;
    record.y = y;
    record.z = z;
    return record;
}

void written_records_read_back_equal() {
    std::vector<MapRecord> records;
    records.push_back(MapRecord::marker(0, 500, -296, 600));

    MapRecord button = mesh(2000, -10, 3000);
    button.pitch = 5;
    button.yaw = 1024;
    button.roll = 7;
    button.name_index = 1;
    button.hit_points = 50;
    button.state = 4;
    button.act = 0xEF;
    button.next = 2;
    records.push_back(button);

    MapRecord billboard = sprite(2100, -20, 3100);
    billboard.sprite = 203 << 7;
    billboard.param16 = 721;
    billboard.param8 = 3;
    billboard.state = 1;
    billboard.act = 0xF0;
    records.push_back(billboard);

    MapRecord lamp = light(9000, -100, 9000);
    lamp.intensity = 300;
    lamp.light_enable = 40;
    lamp.state = 1;
    lamp.act = 0x26;
    lamp.next = 0;
    records.push_back(lamp);

    MapRecord crate = mesh(2050, -10, 3050);
    crate.name_index = 0;
    crate.actor = true;
    records.push_back(crate);

    const auto result = MapWriter::write(
        16, 16, MapSetting::Interior, {"CRATE01", "BUTTON01"}, records);
    const std::optional<MapFile> map = MapFile::parse(result.bytes);
    CHECK(map.has_value());
    if (!map) {
        return;
    }

    CHECK_EQ(16, map->grid_width());
    CHECK(!map->is_outdoor());
    CHECK_EQ((std::vector<std::string>{"CRATE01", "BUTTON01"}), map->names());
    CHECK_EQ(records.size(), map->entities().size());
    CHECK(!map->walk_cut());
    for (std::size_t i = 0; i < records.size(); ++i) {
        const MapRecord& given = records[i];
        const MapEntity* entity =
            map->try_get_entity_at(result.offsets[i]);
        CHECK(entity != nullptr);
        if (!entity) {
            continue;
        }
        CHECK_EQ(given.variant, entity->variant());
        CHECK_EQ(given.x, entity->x);
        CHECK_EQ(given.y, entity->y);
        CHECK_EQ(given.z, entity->z);
        CHECK_EQ(given.x >> 10, entity->cell_x);
        CHECK_EQ(given.z >> 10, entity->cell_z);
        CHECK_EQ(given.actor, entity->is_actor());
        CHECK_EQ(given.state, entity->state_byte);
        CHECK_EQ(given.act, entity->act_type);
        CHECK_EQ(given.next >= 0 ? result.offsets[static_cast<std::size_t>(
                                       given.next)]
                                 : 0,
                 entity->link_next);
    }

    const MapEntity* mesh_entity =
        map->try_get_entity_at(result.offsets[1]);
    CHECK(mesh_entity != nullptr);
    if (mesh_entity) {
        CHECK_EQ(5, mesh_entity->pitch);
        CHECK_EQ(1024, mesh_entity->yaw);
        CHECK_EQ(7, mesh_entity->roll);
        CHECK_EQ(1, mesh_entity->name_index);
        CHECK_EQ(50, mesh_entity->hit_points);
        CHECK_EQ(std::string("BUTTON01"),
                 map->entity_name(*mesh_entity));
    }

    const MapEntity* sprite_entity =
        map->try_get_entity_at(result.offsets[2]);
    CHECK(sprite_entity != nullptr);
    if (sprite_entity) {
        CHECK_EQ(203, sprite_entity->sprite_bank());
        CHECK_EQ(0, sprite_entity->sprite_record());
        CHECK_EQ(721, sprite_entity->param16);
        CHECK_EQ(3, sprite_entity->param8);
    }

    const MapEntity* light_entity =
        map->try_get_entity_at(result.offsets[3]);
    CHECK(light_entity != nullptr);
    if (light_entity) {
        CHECK_EQ(300, light_entity->light_intensity);
        CHECK_EQ(40, light_entity->light_enable);
    }

    const MapEntity* marker =
        map->try_get_entity_at(result.offsets[0]);
    CHECK(marker != nullptr);
    if (marker) {
        CHECK_EQ(0, marker->marker_type);
    }
}

void outdoor_flag_and_empty_cells_read_back() {
    const auto result = MapWriter::write(
        64, 64, MapSetting::Outdoor, {},
        {MapRecord::marker(0, 100, 0, 100)});
    const std::optional<MapFile> map = MapFile::parse(result.bytes);
    CHECK(map.has_value());
    if (!map) {
        return;
    }
    CHECK(map->is_outdoor());
    CHECK_EQ(static_cast<std::size_t>(1), map->entities().size());
    CHECK_EQ(0xFFFFFFFFu, map->cell_head(5, 5));
}

void a_record_outside_the_grid_is_refused() {
    CHECK_THROWS(MapWriter::write(4, 4, MapSetting::Interior, {},
                                  {MapRecord::marker(0, 5000, 0, 100)}));
    CHECK_THROWS(
        MapWriter::write(4, 4, MapSetting::Interior, {"TOOLONGNAME"}, {}));
}

}  // namespace

TEST_SUITE("map_writer") {

TEST_CASE("map_writer: written records read back equal") {
    written_records_read_back_equal();
}

TEST_CASE("map_writer: outdoor flag and empty cells read back") {
    outdoor_flag_and_empty_cells_read_back();
}

TEST_CASE("map_writer: a record outside the grid is refused") {
    a_record_outside_the_grid_is_refused();
}

}  // TEST_SUITE

}  // namespace skynet_tests
