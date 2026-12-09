#include "support/test_support.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <random>
#include <string>
#include <string_view>
#include <vector>

#include "support/bytes_builder.h"
#include "retroeng/core/gltf.h"
#include "retroeng/core/json.h"
#include "retroeng/core/mounts.h"
#include "retroeng/core/png_writer.h"
#include "retroeng/core/virtual_file_system.h"
#include "data/table_rows.h"
#include "formats/map_file.h"
#include "formats/wld_terrain.h"
#include "render/level.h"
#include "core/look.h"
#include "assets/mods/map_layer.h"
#include "assets/mods/map_terrains.h"
#include "assets/mods/material_table.h"
#include "assets/mods/materials.h"
#include "assets/mods/mod_rules.h"
#include "assets/mods/mod_content.h"
#include "assets/missions/mission_file.h"
#include "assets/missions/mission_table.h"
#include "assets/mods/mod_maps.h"
#include "assets/missions/mod_missions.h"
#include "assets/mods/model_replacement.h"
#include "assets/mods/relief_maps.h"
#include "assets/mods/sprite_models.h"
#include "render/weapons/view_model_models.h"

namespace skynet_tests {

using skynet::formats::ByteSpan;
using skynet::formats::GameKind;
using skynet::formats::MapEntity;
using skynet::formats::MapEntityVariant;
using skynet::formats::MapFile;
using skynet::formats::MutableByteSpan;
using skynet::Look;
using skynet::mods::MapEdit;
using skynet::mods::MapEditOp;
using skynet::mods::MapLayer;
using skynet::mods::MapLayerException;
using skynet::mods::MapLayers;
using skynet::mods::MapTerrains;
using skynet::mods::Materials;
using skynet::mods::MaterialTable;
using skynet::mods::ModelAlign;
using skynet::mods::ModelFit;
using skynet::mods::ModelSidecar;
using skynet::mods::ModContent;
using retroeng::ModEntry;
using skynet::missions::MissionFile;
using skynet::missions::MissionTable;
using skynet::missions::PlayerMode;
using skynet::mods::ModMaps;
using skynet::missions::ModMissions;
using skynet::mods::ReliefMaps;
using skynet::mods::SpriteModel;
using skynet::mods::SpriteModels;
using skynet::mods::TextureKey;

namespace {

/// A fresh folder under the system temp directory, removed with its contents.
class TempDir {
public:
    TempDir() {
        static std::atomic<int> counter{0};
        path_ = std::filesystem::temp_directory_path() /
                ("skynet_mods_" +
                 std::to_string(std::random_device{}() & 0x7fffffff) + "_" +
                 std::to_string(counter.fetch_add(1)));
        std::filesystem::create_directories(path_);
    }
    ~TempDir() {
        std::error_code error;
        std::filesystem::remove_all(path_, error);
    }

    TempDir(const TempDir&) = delete;
    TempDir& operator=(const TempDir&) = delete;

    const std::filesystem::path& path() const { return path_; }

private:
    std::filesystem::path path_;
};

void write_file(const std::filesystem::path& path, std::string_view text) {
    std::filesystem::create_directories(path.parent_path());
    std::ofstream stream(path, std::ios::binary);
    stream.write(text.data(), static_cast<std::streamsize>(text.size()));
}

void write_bytes(const std::filesystem::path& path, const Bytes& bytes) {
    std::filesystem::create_directories(path.parent_path());
    std::ofstream stream(path, std::ios::binary);
    const std::vector<std::uint8_t>& data = bytes.data();
    stream.write(reinterpret_cast<const char*>(data.data()),
                 static_cast<std::streamsize>(data.size()));
}

void write_raw(const std::filesystem::path& path,
               const std::vector<std::uint8_t>& data) {
    std::filesystem::create_directories(path.parent_path());
    std::ofstream stream(path, std::ios::binary);
    stream.write(reinterpret_cast<const char*>(data.data()),
                 static_cast<std::streamsize>(data.size()));
}

/// An 8-bit RGBA PNG of straight `rgba` bytes, as SDL_image reads it.
std::vector<std::uint8_t> png_rgba(int width, int height,
                                   const std::vector<std::uint8_t>& rgba) {
    return retroeng::encode_png(width, height, retroeng::PngChannels::Rgba,
                                rgba.data(), rgba.size(),
                                retroeng::DeflateLevel::Optimal, std::nullopt,
                                nullptr);
}

/// The bytes of one triangle of glTF (a 1 x 2 x 1 model, bottom at y = 0).
std::vector<std::uint8_t> triangle_glb() {
    retroeng::GltfPrimitive primitive;
    primitive.positions = {{-0.5f, 0.0f, -0.5f},
                           {0.5f, 0.0f, 0.5f},
                           {0.5f, 2.0f, 0.5f}};
    primitive.indices = {0, 1, 2};
    return retroeng::Gltf::write_glb({primitive}, {}, {});
}

bool near(const retroeng::Vec3& a, const retroeng::Vec3& b,
          float epsilon = 1e-3f) {
    return std::abs(a.x - b.x) < epsilon && std::abs(a.y - b.y) < epsilon &&
           std::abs(a.z - b.z) < epsilon;
}

/// A 1 x 1 map with no entities, as the game reads it.
Bytes minimal_map() {
    Bytes bytes;
    bytes.u32(0).u32(1).u32(1).u32(skynet::formats::MapFile::grid_offset)
        .u32(0xFFFFFFFF);
    bytes.pad_to(skynet::formats::MapFile::defaults_head_offset)
        .u32(0)
        .zeros(4)
        .u32(2);
    bytes.pad_to(skynet::formats::MapFile::grid_offset).u32(0);
    return bytes;
}

std::string long_name(std::size_t length) {
    return std::string(length, 'a');
}

// The game's rules over the engine's catalog: what a mod carries, system mods
// listed and locked, a bad mod.json still mounting.
void mod_catalog_test() {
    using skynet::mods::Carry;
    using skynet::mods::carries;
    TempDir root;
    const std::filesystem::path mods = root.path() / "mods";

    write_file(mods / "plain" / "textures" / "x.png", "png");
    write_file(mods / ".hidden" / "mod.json", R"({"name":"Hidden"})");
    write_file(mods / "readme.txt", "not a mod");

    write_file(mods / "fancy" / "mod.json",
               R"({"name":"Fancy","version":"2","author":"A",)"
               R"("description":"All kinds"})");
    write_file(mods / "fancy" / "textures" / "a" / "b.png", "png");
    write_file(mods / "fancy" / "models" / "m.glb", "glb");
    write_file(mods / "fancy" / "tables" / "t.json", "{}");

    write_file(mods / "notes" / "tables" / "notes.txt", "not a table");

    write_file(mods / "bad" / "mod.json", R"({"nope":1})");

    const std::vector<ModEntry> entries =
        skynet::mods::scan_mods(mods.string(), {"fancy"});
    CHECK_EQ(static_cast<std::size_t>(4), entries.size());
    if (entries.size() != 4) {
        return;
    }

    CHECK(entries[0].name == "bad");
    CHECK(entries[0].health == retroeng::ModHealth::BadManifest);
    CHECK(entries[0].problem.has_value());
    CHECK(!carries(entries[0], Carry::Textures));
    CHECK(entries[0].mounts());

    CHECK(entries[1].name == "fancy");
    CHECK(entries[1].kind == retroeng::ModKind::System);

    CHECK(entries[2].name == "notes");
    CHECK(!carries(entries[2], Carry::Tables));

    CHECK(entries[3].name == "plain");
    CHECK(entries[3].kind == retroeng::ModKind::User);
    CHECK(carries(entries[3], Carry::Textures));
    CHECK(!carries(entries[3], Carry::Models));
    CHECK(entries[3].title() == "plain");

    const std::vector<ModEntry> all = skynet::mods::scan_mods(mods.string(), {});
    CHECK_EQ(static_cast<std::size_t>(4), all.size());
    if (all.size() != 4) {
        return;
    }
    const ModEntry& fancy = all[1];
    CHECK(fancy.kind == retroeng::ModKind::User);
    CHECK(fancy.title() == "Fancy");
    CHECK(carries(fancy, Carry::Textures));
    CHECK(carries(fancy, Carry::Models));
    CHECK(carries(fancy, Carry::Tables));

    CHECK(skynet::mods::scan_mods((root.path() / "missing").string(), {}).empty());
}

void mod_maps_test() {
    CHECK(ModMaps::path_of(7) == "maps/MAP.007");
    CHECK(ModMaps::path_of(720) == "maps/MAP.720");

    CHECK_EQ(210, ModMaps::map_of("MAP.210"));
    CHECK_EQ(7, ModMaps::map_of("map.007"));
    CHECK_EQ(-1, ModMaps::map_of("MAP.72"));
    CHECK_EQ(-1, ModMaps::map_of("MAP.2100"));
    CHECK_EQ(-1, ModMaps::map_of("MAP.210.layer.json"));
    CHECK_EQ(-1, ModMaps::map_of("MAP.abc"));
    CHECK_EQ(-1, ModMaps::map_of("XAP.210"));
    CHECK_EQ(-1, ModMaps::map_of("MAP.-10"));
    CHECK(ModMaps::numbers(nullptr).empty());
    CHECK(!ModMaps::find(nullptr, 7).has_value());

    TempDir root;
    const std::filesystem::path mods = root.path() / "mods";
    const Bytes map = minimal_map();
    write_bytes(mods / "maps" / "MAP.007", map);
    write_bytes(mods / "maps" / "map.210", map);
    write_file(mods / "maps" / "MAP.210.layer.json", "{}");
    write_bytes(mods / "maps" / "WLD.210", map);
    write_file(mods / "maps" / "MAP.008", "nope");

    retroeng::VirtualFileSystem vfs;
    vfs.mount(std::make_shared<retroeng::FolderMount>(mods.string()));
    CHECK(ModMaps::numbers(&vfs) == std::vector<int>({7, 8, 210}));
    CHECK(ModMaps::find(&vfs, 7).has_value());
    CHECK_EQ(map.size(), ModMaps::find(&vfs, 7)->size());
    CHECK(ModMaps::find(&vfs, 210).has_value());
    CHECK(!ModMaps::find(&vfs, 8).has_value());
    CHECK(!ModMaps::find(&vfs, 9).has_value());
}

// ---- Terrains ----------------------------------------------------------------

Bytes minimal_wld() {
    constexpr int chunk_cells = 128 * 128;
    constexpr int chunk_size = 22 + 4 * chunk_cells;
    Bytes bytes;
    bytes.u32(0).u32(2).u32(2).pad_to(0x90);
    const int data_start = 0x90 + 16;
    for (int i = 0; i < 4; ++i) {
        bytes.u32(static_cast<std::uint32_t>(data_start + i * chunk_size));
    }
    for (int i = 0; i < 4; ++i) {
        bytes.zeros(static_cast<std::size_t>(chunk_size));
    }
    return bytes;
}

void map_terrains_test() {
    CHECK(MapTerrains::path_of(210) == "maps/WLD.210");
    CHECK(MapTerrains::file_name(7) == "WLD.007");

    CHECK_EQ(210, MapTerrains::map_of("WLD.210"));
    CHECK_EQ(7, MapTerrains::map_of("wld.007"));
    CHECK_EQ(72, MapTerrains::map_of("WLD.72"));
    CHECK_EQ(7, MapTerrains::map_of("WLD. 7 "));
    CHECK_EQ(-1, MapTerrains::map_of("WLD.abc"));
    CHECK_EQ(-1, MapTerrains::map_of("WLD.-10"));
    CHECK_EQ(-1, MapTerrains::map_of("WLD."));
    CHECK_EQ(-1, MapTerrains::map_of("WLD.210.layer.json"));
    CHECK_EQ(-1, MapTerrains::map_of("XLD.210"));
    CHECK_EQ(-1, MapTerrains::map_of("WLD.99999999999"));
    CHECK(!MapTerrains::find(nullptr, 210).has_value());

    TempDir root;
    const std::filesystem::path mods = root.path() / "mods";
    const Bytes wld = minimal_wld();
    write_bytes(mods / "maps" / "WLD.210", wld);
    write_file(mods / "maps" / "WLD.211", "not a wld");

    retroeng::VirtualFileSystem vfs;
    vfs.mount(std::make_shared<retroeng::FolderMount>(mods.string()));
    CHECK(MapTerrains::find(&vfs, 210).has_value());
    CHECK_EQ(wld.size(), MapTerrains::find(&vfs, 210)->size());
    CHECK(!MapTerrains::find(&vfs, 211).has_value());
    CHECK(!MapTerrains::find(&vfs, 212).has_value());

    MapTerrains::install(&vfs);
    MapTerrains::install(nullptr);
}

// ---- Map layers --------------------------------------------------------------

/// A 1 x 1 map: cell 0 holds a variant-1 mesh ("WALL") then a variant-3 marker.
Bytes layer_map(std::uint32_t defaults_head = 0) {
    Bytes bytes;
    bytes.u32(0).u32(1).u32(1).u32(MapFile::grid_offset).u32(0xFFFFFFFF);
    bytes.ascii("WALL").zeros(4);
    bytes.pad_to(MapFile::defaults_head_offset)
        .u32(defaults_head)
        .zeros(4)
        .u32(2);
    const auto mesh = static_cast<std::uint32_t>(MapFile::grid_offset + 4);
    const auto marker = mesh + 48;
    bytes.pad_to(MapFile::grid_offset).u32(mesh);

    bytes.u32(marker)
        .u32(0)
        .u32(100)
        .u32(static_cast<std::uint32_t>(-200))
        .u32(300)
        .u8(1)
        .u32(mesh + 25);
    bytes.u32(0).u32(1024).u32(0x7FF).u16(0).u16(40).u16(0x1234).u8(6).u32(0);

    bytes.u32(0)
        .u32(0)
        .u32(10)
        .u32(20)
        .u32(30)
        .u8(3)
        .u32(marker + 25);
    bytes.u16(299 * 128 + 2).u16(25).u8(9).u8(0).u32(0).u8(46);
    return bytes;
}

/// layer_map() with a per-name default for "WALL": hp 77, state 3, a link whose
/// action is 9 (and whose record is at link_at).
Bytes layer_map_with_defaults(int& link_at) {
    constexpr int node_size = 13;
    const int node = MapFile::grid_offset + 4 + 48 + 36;
    link_at = node + node_size;
    Bytes bytes = layer_map(static_cast<std::uint32_t>(node));
    bytes.u32(0)
        .u16(0)
        .u32(static_cast<std::uint32_t>(link_at))
        .u16(77)
        .u8(3);
    bytes.u8(2).u16(0).u16(0).u32(0).u8(9);
    return bytes;
}

std::vector<std::uint8_t> utf8_of(std::string_view text) {
    return std::vector<std::uint8_t>(text.begin(), text.end());
}

MapEdit set_edit(int key, std::map<std::string, int> fields,
                 std::optional<std::string> name = std::nullopt) {
    MapEdit edit;
    edit.op = MapEditOp::Set;
    edit.key = key;
    edit.fields = std::move(fields);
    edit.name = std::move(name);
    return edit;
}

MapEdit add_edit(int key, std::map<std::string, int> fields,
                 std::optional<std::string> name = std::nullopt) {
    MapEdit edit;
    edit.op = MapEditOp::Add;
    edit.key = key;
    edit.fields = std::move(fields);
    edit.name = std::move(name);
    return edit;
}

void map_layer_parse_test() {
    const MapLayer empty = MapLayer::parse(
        ByteSpan(utf8_of(R"({"format":"skynet-layer","version":1,)"
                         R"("base":"MAP.210"})")));
    CHECK(empty.base() == "MAP.210");
    CHECK(empty.is_empty());
    CHECK(empty.edits().empty());
    CHECK(empty.names().empty());

    const std::string text = R"({
  "format": "skynet-layer",
  "version": 1,
  "base": "MAP.210",
  "edits": [
    {"op": "set", "key": 100, "x": 500, "name": "BOX", "actor": true, "flags": 1},
    {"op": "add", "key": 16777216, "variant": 1, "x": 5, "z": 7, "name": "CRATE", "convoy": false},
    {"op": "delete", "key": 200}
  ],
  "names": ["EXTRA"]
})";
    const MapLayer layer = MapLayer::parse(ByteSpan(utf8_of(text)));
    CHECK(layer.base() == "MAP.210");
    CHECK(!layer.is_empty());
    CHECK_EQ(static_cast<std::size_t>(3), layer.edits().size());
    CHECK(layer.names() == std::vector<std::string>({"EXTRA"}));
    if (layer.edits().size() == 3) {
        const MapEdit& set = layer.edits()[0];
        CHECK(set.op == MapEditOp::Set);
        CHECK_EQ(100, set.key);
        CHECK_EQ(1, set.fields.at("actor"));
        CHECK_EQ(1, set.fields.at("flags"));
        CHECK(set.name == "BOX");
        const MapEdit& add = layer.edits()[1];
        CHECK(add.op == MapEditOp::Add);
        CHECK_EQ(16777216, add.key);
        CHECK_EQ(0, add.fields.at("convoy"));
        CHECK(add.name == "CRATE");
        const MapEdit& remove = layer.edits()[2];
        CHECK(remove.op == MapEditOp::Delete);
        CHECK_EQ(200, remove.key);
        CHECK(remove.fields.empty());
    }

    const std::vector<std::uint8_t> round = layer.to_bytes();
    const std::string again(round.begin(), round.end());
    CHECK(again.find("\"format\": \"skynet-layer\"") != std::string::npos);
    CHECK(again.find("\"op\": \"set\"") != std::string::npos);
    CHECK(again.find("\"actor\": true") != std::string::npos);
    CHECK(again.find("\"convoy\": false") != std::string::npos);
    CHECK(again.back() == '\n');
    const MapLayer parsed = MapLayer::parse(ByteSpan{round});
    CHECK(parsed.base() == layer.base());
    CHECK_EQ(layer.edits().size(), parsed.edits().size());
    CHECK(parsed.names() == layer.names());

    const auto bad = [](std::string_view json) {
        return MapLayer::parse(ByteSpan(utf8_of(json)));
    };
    CHECK_THROWS(bad(R"({"format":"other","version":1,"base":"MAP.210"})"));
    CHECK_THROWS(bad(R"({"format":"skynet-layer","version":2,"base":"MAP.210"})"));
    CHECK_THROWS(bad(R"({"format":"skynet-layer","version":1,"base":"MAP.21"})"));
    CHECK_THROWS(bad(R"({"format":"skynet-layer","version":1,"base":"MAP.210","extra":1})"));
    CHECK_THROWS(bad(R"({"format":"skynet-layer","version":1,"base":"MAP.210",)"
                     R"("edits":[{"op":"set","key":1,"size":2}]})"));
    CHECK_THROWS(bad(R"({"format":"skynet-layer","version":1,"base":"MAP.210",)"
                     R"("edits":[{"op":"move","key":1}]})"));
    CHECK_THROWS(bad(R"({"format":"skynet-layer","version":1,"base":"MAP.210",)"
                     R"("edits":[{"op":"set","key":0,"x":1}]})"));
    CHECK_THROWS(bad(R"({"format":"skynet-layer","version":1,"base":"MAP.210",)"
                     R"("edits":[{"op":"delete","key":1,"x":2}]})"));
    CHECK_THROWS(bad(R"({"format":"skynet-layer","version":1,"base":"MAP.210",)"
                     R"("edits":[{"op":"add","key":16777216,"x":1}]})"));
    CHECK_THROWS(bad(R"({"format":"skynet-layer","version":1,"base":"MAP.210",)"
                     R"("edits":[{"op":"set","key":1,"actor":"yes"}]})"));
    CHECK_THROWS(bad(R"({"format":"skynet-layer","version":1,"base":"MAP.210",)"
                     R"("names":[1]})"));

    CHECK(MapLayer::path_of("MAP.210") == "maps/MAP.210.layer.json");
    CHECK(MapLayer::is_layer_name("MAP.210"));
    CHECK(MapLayer::is_layer_name("my-layer_2"));
    CHECK(MapLayer::is_layer_name(long_name(64)));
    CHECK(!MapLayer::is_layer_name(""));
    CHECK(!MapLayer::is_layer_name(long_name(65)));
    CHECK(!MapLayer::is_layer_name("a/b"));
    CHECK(!MapLayer::is_layer_name("a\\b"));
    CHECK(!MapLayer::is_layer_name("a..b"));
    CHECK(!MapLayer::is_layer_name("a b"));
}

void map_layer_apply_test() {
    const Bytes bytes = layer_map();
    const std::optional<MapFile> parsed = MapFile::parse(ByteSpan{bytes.data()});
    CHECK(parsed.has_value());
    if (!parsed) {
        return;
    }
    const MapFile& base = *parsed;
    CHECK_EQ(static_cast<std::size_t>(2), base.entities().size());
    if (base.entities().size() != 2) {
        return;
    }
    const int mesh = base.entities()[0].file_offset;
    const int marker = base.entities()[1].file_offset;
    CHECK_EQ(MapFile::grid_offset + 4, mesh);

    const MapFile untouched = MapLayer("MAP.210", {}).apply(210, base);
    CHECK_EQ(base.entities().size(), untouched.entities().size());
    CHECK(untouched.names() == base.names());

    const MapLayer set_layer(
        "MAP.210", {set_edit(mesh, {{"x", 500}, {"z", 1500}}, "BOX")});
    const MapFile set = set_layer.apply(210, base);
    CHECK_EQ(static_cast<std::size_t>(2), set.entities().size());
    const MapEntity& moved = set.entities()[0];
    CHECK_EQ(500, moved.x);
    CHECK_EQ(-200, moved.y);
    CHECK_EQ(1500, moved.z);
    CHECK_EQ(0, moved.cell_x);   // floor(500 / 1024)
    CHECK_EQ(1, moved.cell_z);   // floor(1500 / 1024)
    CHECK_EQ(40, moved.hit_points);
    CHECK_EQ(1, moved.name_index);
    CHECK(set.entity_name(moved) == "BOX");
    CHECK(set.names() == std::vector<std::string>({"WALL", "BOX"}));
    CHECK(!moved.uses_defaults);

    const MapFile enemy5 = MapLayer("MAP.210", {set_edit(marker, {{"enemy", 5}})})
                               .apply(210, base);
    const MapEntity& five = enemy5.entities()[1];
    CHECK_EQ(5, five.enemy_type);
    CHECK_EQ(5, five.act_type);
    CHECK(!five.convoy);
    CHECK(five.is_marker());

    const MapFile enemy300 =
        MapLayer("MAP.210", {set_edit(marker, {{"enemy", 300}})})
            .apply(210, base);
    const MapEntity& mod_robot = enemy300.entities()[1];
    CHECK_EQ(300, mod_robot.enemy_type);
    CHECK_EQ(46, mod_robot.act_type);  // the byte keeps what it had

    const MapFile convoy =
        MapLayer("MAP.210",
                 {set_edit(marker, {{"enemy", 7}, {"convoy", 1}})})
            .apply(210, base);
    const MapEntity& truck = convoy.entities()[1];
    CHECK_EQ(7, truck.enemy_type);
    CHECK(truck.convoy);
    CHECK_EQ(0x87, truck.act_type);

    const MapFile added =
        MapLayer("MAP.210",
                 {add_edit(MapFile::first_added_key,
                           {{"variant", 1}, {"x", 5}, {"z", 7}}, "CRATE")})
            .apply(210, base);
    CHECK_EQ(static_cast<std::size_t>(3), added.entities().size());
    const MapEntity& crate = added.entities().back();
    CHECK_EQ(MapFile::first_added_key, crate.file_offset);
    CHECK(crate.variant() == MapEntityVariant::Mesh);
    CHECK_EQ(5, crate.x);
    CHECK_EQ(7, crate.z);
    CHECK_EQ(0, crate.cell_x);
    CHECK_EQ(0, crate.cell_z);
    CHECK(added.entity_name(crate) == "CRATE");
    CHECK_EQ(1, crate.name_index);

    const MapFile removed =
        MapLayer("MAP.210", {MapEdit::remove(marker)}).apply(210, base);
    CHECK_EQ(static_cast<std::size_t>(1), removed.entities().size());
    CHECK_EQ(mesh, removed.entities()[0].file_offset);

    const auto apply = [&base](const MapLayer& layer) {
        return layer.apply(210, base);
    };
    CHECK_THROWS(
        MapLayer("MAP.211", {MapEdit::remove(mesh)}).apply(210, base));
    CHECK_THROWS(apply(MapLayer("MAP.210", {set_edit(mesh + 10, {{"x", 1}})})));
    CHECK_THROWS(apply(MapLayer("MAP.210", {MapEdit::remove(mesh + 10)})));
    CHECK_THROWS(apply(MapLayer("MAP.210", {add_edit(5, {{"variant", 1}})})));
    CHECK_THROWS(apply(MapLayer(
        "MAP.210",
        {add_edit(MapFile::first_added_key, {{"variant", 1}}),
         add_edit(MapFile::first_added_key, {{"variant", 1}})})));
    CHECK_THROWS(apply(MapLayer("MAP.210", {set_edit(mesh, {{"variant", 4}})})));
    CHECK_THROWS(apply(MapLayer("MAP.210", {set_edit(mesh, {{"flags", 0x08}})})));
    CHECK_THROWS(apply(MapLayer("MAP.210", {set_edit(mesh, {{"hitPoints", 65536}})})));
    CHECK_THROWS(apply(MapLayer("MAP.210", {set_edit(marker, {{"sprite", 70000}})})));
    CHECK_THROWS(apply(MapLayer("MAP.210", {set_edit(marker, {{"enemy", 1024}})})));
    CHECK_THROWS(apply(MapLayer(
        "MAP.210",
        {set_edit(mesh, {{"destroyType", 1}, {"destroyParam", 40000}})})));

    int link_at = 0;
    const Bytes with_defaults = layer_map_with_defaults(link_at);
    const std::optional<MapFile> defaults_map =
        MapFile::parse(ByteSpan{with_defaults.data()});
    CHECK(defaults_map.has_value());
    if (!defaults_map) {
        return;
    }
    CHECK_EQ(static_cast<std::size_t>(1), defaults_map->defaults().size());
    const MapEntity& wall = defaults_map->entities()[0];
    CHECK_EQ(77, wall.hit_points);
    CHECK_EQ(3, wall.state_byte);
    CHECK(wall.uses_defaults);
    CHECK(wall.link.has_value());
    if (wall.link) {
        CHECK_EQ(link_at, wall.link->offset);
        CHECK_EQ(9, wall.act_type);
    }

    const MapFile defaulted =
        MapLayer("MAP.210",
                 {add_edit(MapFile::first_added_key, {{"variant", 1}}, "WALL")})
            .apply(210, *defaults_map);
    const MapEntity& fresh = defaulted.entities().back();
    CHECK_EQ(0, fresh.name_index);
    CHECK_EQ(77, fresh.hit_points);
    CHECK_EQ(3, fresh.state_byte);
    CHECK_EQ(9, fresh.act_type);
    CHECK(fresh.link.has_value());
    CHECK(fresh.uses_defaults);

    const MapFile own =
        MapLayer("MAP.210",
                 {add_edit(MapFile::first_added_key,
                           {{"variant", 1}, {"hitPoints", 5}}, "WALL")})
            .apply(210, *defaults_map);
    CHECK_EQ(5, own.entities().back().hit_points);
    CHECK(!own.entities().back().uses_defaults);
}

void map_layers_test() {
    const Bytes map_bytes = layer_map();
    const std::optional<MapFile> parsed =
        MapFile::parse(ByteSpan{map_bytes.data()});
    CHECK(parsed.has_value());
    if (!parsed) {
        return;
    }
    const MapFile& base = *parsed;
    const int mesh = base.entities()[0].file_offset;

    TempDir root;
    const std::filesystem::path mods = root.path() / "mods";
    const std::string set_layer =
        R"({"format":"skynet-layer","version":1,"base":"MAP.210",)"
        R"("edits":[{"op":"set","key":)" +
        std::to_string(mesh) + R"(,"x":42}]})";
    write_file(mods / "maps" / "MAP.210.layer.json", set_layer);
    write_file(mods / "maps" / "named.layer.json",
               R"({"format":"skynet-layer","version":1,"base":"MAP.210"})");
    write_file(mods / "maps" / "empty.layer.json",
               R"({"format":"skynet-layer","version":1,"base":"MAP.210"})");
    write_file(mods / "maps" / "broken.layer.json", "not json");
    write_file(mods / "maps" / "wrong.layer.json",
               R"({"format":"skynet-layer","version":1,"base":"MAP.211"})");

    retroeng::VirtualFileSystem vfs;
    vfs.mount(std::make_shared<retroeng::FolderMount>(mods.string()));

    CHECK(MapLayers::find(nullptr, "MAP.210") == std::nullopt);
    CHECK(!MapLayers::find(&vfs, "a/b").has_value());
    const std::optional<MapLayer> found = MapLayers::find(&vfs, "MAP.210");
    CHECK(found.has_value());
    if (found) {
        CHECK(found->base() == "MAP.210");
        CHECK_EQ(static_cast<std::size_t>(1), found->edits().size());
    }
    CHECK(MapLayers::find(&vfs, "missing") == std::nullopt);
    CHECK(MapLayers::find(&vfs, "empty")->is_empty());
    CHECK_THROWS(MapLayers::find(&vfs, "broken"));

    CHECK(MapLayers::edit_bytes(&vfs, "MAP.210").has_value());
    CHECK(!MapLayers::edit_bytes(&vfs, "empty").has_value());
    CHECK(!MapLayers::edit_bytes(&vfs, "missing").has_value());
    CHECK(!MapLayers::edit_bytes(nullptr, "MAP.210").has_value());

    const MapFile resolved =
        MapLayers::resolve(&vfs, 210, "MAP.210", base);
    CHECK_EQ(42, resolved.entities()[0].x);
    const MapFile wrong_base = MapLayers::resolve(&vfs, 210, "wrong", base);
    CHECK_EQ(100, wrong_base.entities()[0].x);
    const MapFile missing = MapLayers::resolve(&vfs, 210, "missing", base);
    CHECK_EQ(100, missing.entities()[0].x);

    CHECK_EQ(210, MapLayers::base_of("MAP.210"));
    CHECK_EQ(210, MapLayers::base_of("named", &vfs));
    CHECK_EQ(-1, MapLayers::base_of("named"));
    CHECK_EQ(-1, MapLayers::base_of("broken", &vfs));
    CHECK_EQ(-1, MapLayers::base_of("missing", &vfs));
    CHECK_EQ(-1, MapLayers::base_of("a/b", &vfs));

    MapLayers::install(&vfs);
    MapLayers::install(nullptr);
}

// ---- Materials ---------------------------------------------------------------

bool surface_is(const retroeng::render::Surface& surface,
                retroeng::render::SurfacePreset preset, float roughness = 1.0f,
                float specular = 1.0f) {
    return surface.preset == preset && surface.roughness == roughness &&
           surface.specular == specular;
}

void material_table_test() {
    CHECK(MaterialTable::key(230, 14) == "230/014");
    CHECK(MaterialTable::key(7, 1) == "007/001");

    const std::string text = R"({
  // comments and trailing commas are allowed
  "default": "matte",
  "banks": {
    "210": "stone",
    "211": { "preset": "metal", "roughness": 0.5, "specular": 2 },
  },
  "textures": {
    "230/014": "metal",
    "230/15": { "preset": "painted", "roughness": 0.8 },
  },
  "patterns": {
    "23?/01*": "concrete",
    "230/01*": "wood",
  },
  "comment": "free text",
})";
    const MaterialTable table = MaterialTable::parse(ByteSpan(utf8_of(text)));
    CHECK(table.default_surface.has_value());
    CHECK(surface_is(*table.default_surface,
                     retroeng::render::SurfacePreset::Matte));
    CHECK(table.banks.size() == 2u);
    CHECK(table.textures.size() == 2u);
    CHECK(table.patterns.size() == 2u);

    CHECK(surface_is(table.resolve(230, 14), retroeng::render::SurfacePreset::Metal));
    CHECK(surface_is(table.resolve(230, 15), retroeng::render::SurfacePreset::Painted,
                     0.8f));
    // Both patterns match "230/19"; the last one wins.
    CHECK(surface_is(table.resolve(230, 19), retroeng::render::SurfacePreset::Wood));
    CHECK(surface_is(table.resolve(231, 10),
                     retroeng::render::SurfacePreset::Concrete));
    CHECK(surface_is(table.resolve(999, 0), retroeng::render::SurfacePreset::Matte));
    CHECK(surface_is(table.resolve(210, 0), retroeng::render::SurfacePreset::Stone));
    CHECK(surface_is(table.resolve_bank(211),
                     retroeng::render::SurfacePreset::Metal, 0.5f, 2.0f));

    CHECK(MaterialTable::preset_of("SCREEN") ==
          retroeng::render::SurfacePreset::Glass);
    CHECK(MaterialTable::preset_of("Matte") ==
          retroeng::render::SurfacePreset::Matte);
    CHECK(MaterialTable::preset_of("emissive") ==
          retroeng::render::SurfacePreset::Emissive);
    CHECK(!MaterialTable::preset_of("").has_value());
    CHECK(!MaterialTable::preset_of("1").has_value());
    CHECK(!MaterialTable::preset_of("metals").has_value());
    CHECK(MaterialTable::name_of(retroeng::render::SurfacePreset::Painted) ==
          "painted");

    CHECK(MaterialTable::matches("*", ""));
    CHECK(MaterialTable::matches("*", "abc"));
    CHECK(MaterialTable::matches("23?/1*", "230/10"));
    CHECK(!MaterialTable::matches("23?/1*", "23/10"));
    CHECK(MaterialTable::matches("?b", "ab"));
    CHECK(!MaterialTable::matches("", "a"));
    CHECK(MaterialTable::matches("", ""));

    const auto bad = [](std::string_view json) {
        return MaterialTable::parse(ByteSpan(utf8_of(json)));
    };
    CHECK_THROWS(bad(R"({"extra": 1})"));
    CHECK_THROWS(bad(R"({"default": "shiny"})"));
    CHECK_THROWS(bad(R"({"banks": {"21x": "stone"}})"));
    CHECK_THROWS(bad(R"({"textures": {"230": "metal"}})"));
    CHECK_THROWS(bad(R"({"textures": {"230/": "metal"}})"));
    CHECK_THROWS(bad(R"({"patterns": {"a/b": "metal"}})"));
    CHECK_THROWS(bad(R"({"default": {"preset": "stone", "extra": 1}})"));
    CHECK_THROWS(bad(R"({"default": {"roughness": 0.5}})"));
    CHECK_THROWS(bad(R"({"default": {"preset": "stone", "roughness": -1}})"));
    CHECK_THROWS(bad(R"({"default": {"preset": "stone", "specular": 1e999}})"));

    MaterialTable built;
    built.default_surface = retroeng::render::Surface{
        retroeng::render::SurfacePreset::Stone};
    built.banks[210] = retroeng::render::Surface{
        retroeng::render::SurfacePreset::Concrete};
    built.textures[std::make_pair(230, 14)] = retroeng::render::Surface{
        retroeng::render::SurfacePreset::Metal, 0.5f, 1.25f};
    built.patterns.emplace_back(
        "23?/01*",
        retroeng::render::Surface{retroeng::render::SurfacePreset::Wood});
    const std::vector<std::uint8_t> written = built.to_json("Ported");
    const std::string written_text(written.begin(), written.end());
    CHECK(written_text.find("\"comment\": \"Ported\"") != std::string::npos);
    CHECK(written_text.find("\"default\": \"stone\"") != std::string::npos);
    CHECK(written_text.find("\"210\": \"concrete\"") != std::string::npos);
    CHECK(written_text.find("\"roughness\": 0.5") != std::string::npos);
    CHECK(written_text.find("\"specular\": 1.25") != std::string::npos);
    CHECK(written_text.back() == '\n');
    const MaterialTable round = MaterialTable::parse(ByteSpan(written));
    CHECK(surface_is(round.resolve(230, 14),
                     retroeng::render::SurfacePreset::Metal, 0.5f, 1.25f));
    CHECK(surface_is(round.resolve(230, 19),
                     retroeng::render::SurfacePreset::Wood));
    CHECK(surface_is(round.resolve_bank(210),
                     retroeng::render::SurfacePreset::Concrete));

    MaterialTable base;
    base.default_surface =
        retroeng::render::Surface{retroeng::render::SurfacePreset::Stone};
    base.banks[1] = retroeng::render::Surface{
        retroeng::render::SurfacePreset::Stone};
    base.patterns.emplace_back(
        "*", retroeng::render::Surface{retroeng::render::SurfacePreset::Matte});
    MaterialTable later;
    later.banks[1] =
        retroeng::render::Surface{retroeng::render::SurfacePreset::Metal};
    later.textures[std::make_pair(2, 3)] =
        retroeng::render::Surface{retroeng::render::SurfacePreset::Wood};
    later.patterns.emplace_back(
        "2/3", retroeng::render::Surface{retroeng::render::SurfacePreset::Glass});
    const MaterialTable over = base.over(later);
    CHECK(surface_is(over.resolve_bank(1),
                     retroeng::render::SurfacePreset::Metal));
    CHECK(surface_is(over.resolve_bank(9),
                     retroeng::render::SurfacePreset::Stone));
    CHECK(over.textures.size() == 1u);
    CHECK(surface_is(over.resolve(2, 3),
                     retroeng::render::SurfacePreset::Wood));
    CHECK(over.patterns.size() == 2u);
    CHECK(surface_is(over.resolve(2, 4),
                     retroeng::render::SurfacePreset::Matte));

    const MaterialTable removed = over.with_texture(2, 3, std::nullopt);
    CHECK(removed.textures.empty());
    CHECK(surface_is(removed.resolve(2, 4),
                     retroeng::render::SurfacePreset::Matte));
}

void materials_test() {
    CHECK(Materials::shipped_resource(GameKind::SkyNet) ==
          "materials/skynet.json");
    CHECK(Materials::shipped_resource(GameKind::FutureShock) ==
          "materials/futureshock.json");
    CHECK(!Materials::shipped_resource(GameKind::None).has_value());

    const MaterialTable skynet = Materials::shipped(GameKind::SkyNet);
    CHECK(surface_is(skynet.resolve(13, 0),
                     retroeng::render::SurfacePreset::Painted));
    CHECK(surface_is(skynet.resolve_bank(9999),
                     retroeng::render::SurfacePreset::Matte));
    const MaterialTable shock = Materials::shipped(GameKind::FutureShock);
    CHECK(shock.resolve(204, 0).preset ==
          retroeng::render::SurfacePreset::Metal);
    const MaterialTable none = Materials::shipped(GameKind::None);
    CHECK(!none.default_surface.has_value());
    CHECK(none.banks.empty());

    TempDir root;
    const std::filesystem::path mods = root.path();
    write_file(mods / "a" / "materials.json",
               R"({"textures": {"013/000": "stone"}})");
    write_file(mods / "b" / "materials.json",
               R"({"textures": {"013/000": "metal"}})");
    write_file(mods / "c" / "materials.json", "not json");

    retroeng::VirtualFileSystem vfs;
    vfs.mount(std::make_shared<retroeng::FolderMount>((mods / "a").string()));
    vfs.mount(std::make_shared<retroeng::FolderMount>((mods / "b").string()));
    vfs.mount(std::make_shared<retroeng::FolderMount>((mods / "c").string()));

    const MaterialTable stacked = Materials::stack(skynet, &vfs);
    CHECK(surface_is(stacked.resolve(13, 0),
                     retroeng::render::SurfacePreset::Metal));
    CHECK(surface_is(stacked.resolve(13, 4),
                     retroeng::render::SurfacePreset::Concrete));
    CHECK(Materials::stack(skynet, nullptr).banks.size() == skynet.banks.size());
    CHECK(!Materials::stack(skynet, nullptr).textures.empty());
    CHECK(surface_is(Materials::stack(skynet, nullptr).resolve(13, 0),
                     retroeng::render::SurfacePreset::Painted));

    Materials::invalidate();
    const MaterialTable first = Materials::current(GameKind::SkyNet, &vfs);
    CHECK(surface_is(first.resolve(13, 0),
                     retroeng::render::SurfacePreset::Metal));

    write_file(mods / "b" / "materials.json",
               R"({"textures": {"013/000": "wood"}})");
    const MaterialTable cached = Materials::current(GameKind::SkyNet, &vfs);
    CHECK(surface_is(cached.resolve(13, 0),
                     retroeng::render::SurfacePreset::Metal));
    Materials::invalidate();
    const MaterialTable reloaded = Materials::current(GameKind::SkyNet, &vfs);
    CHECK(surface_is(reloaded.resolve(13, 0),
                     retroeng::render::SurfacePreset::Wood));
}

// ------------------------------------------------------------ ReliefMaps

void relief_maps_test() {
    std::vector<std::uint8_t> grey(16 * 16 * 4, 128);
    for (std::size_t i = 3; i < grey.size(); i += 4) {
        grey[i] = 255;
    }

    const auto [flat_normal, flat_roughness] =
        ReliefMaps::make(ByteSpan{grey}, 16, 16, 1, 4, true);
    CHECK_EQ(static_cast<std::size_t>(16 * 16 * 3), flat_normal.size());
    CHECK_EQ(static_cast<std::size_t>(16 * 16), flat_roughness.size());
    for (std::size_t i = 0; i < 16 * 16; ++i) {
        CHECK_EQ(static_cast<std::uint8_t>(128), flat_normal[i * 3]);
        CHECK_EQ(static_cast<std::uint8_t>(128), flat_normal[i * 3 + 1]);
        CHECK_EQ(static_cast<std::uint8_t>(255), flat_normal[i * 3 + 2]);
        CHECK(flat_roughness[i] >=
              static_cast<std::uint8_t>(ReliefMaps::min_roughness * 255));
    }

    // Brighter to the right (+u) and further down (+v) in the middle of a
    // clamped ramp: the normal tilts away from the bright side.
    std::vector<std::uint8_t> ramp(32 * 32 * 4);
    for (int y = 0; y < 32; ++y) {
        for (int x = 0; x < 32; ++x) {
            const auto value =
                static_cast<std::uint8_t>(x * 4 + y * 2);
            const std::size_t at =
                (static_cast<std::size_t>(y) * 32 + x) * 4;
            ramp[at] = value;
            ramp[at + 1] = value;
            ramp[at + 2] = value;
            ramp[at + 3] = 255;
        }
    }
    const auto [normal, roughness] =
        ReliefMaps::make(ByteSpan{ramp}, 32, 32, 1, 4, false);
    const std::size_t o = (static_cast<std::size_t>(16) * 32 + 16) * 3;
    CHECK(normal[o] < 128);
    CHECK(normal[o + 1] < 128);
    CHECK(normal[o] < normal[o + 1]);
    CHECK(normal[o + 2] > 200);
    CHECK_EQ(static_cast<std::size_t>(32 * 32), roughness.size());

    CHECK_THROWS(ReliefMaps::make(ByteSpan{grey}, 16, 16, 3, 4, true));
    CHECK_THROWS(ReliefMaps::make(ByteSpan{grey}, 16, 16, 0, 4, true));
    std::vector<std::uint8_t> short_bytes(16);
    CHECK_THROWS(ReliefMaps::make(ByteSpan{short_bytes}, 16, 16, 1, 4, true));
}

// --------------------------------------------------------- ModelSidecar

void model_sidecar_test() {
    const ModelSidecar defaults = ModelSidecar::parse("{}");
    CHECK(defaults.fit == ModelFit::Height);
    CHECK(defaults.align == ModelAlign::Base);
    CHECK_EQ(1.0f, defaults.scale);
    CHECK_EQ(static_cast<std::size_t>(1), defaults.frames.size());
    CHECK_EQ(0, defaults.frames[0]);
    CHECK(!defaults.all_frames);
    CHECK(defaults.frame_models.empty());

    const ModelSidecar full = ModelSidecar::parse(
        R"({"rotation":[0,90,0],"offset":[1,2,3],"scale":2,"fit":"box",)"
        R"("align":"centre","frames":"2-4",)"
        R"("frameModels":[{"model":"open","frames":"0-1"}]})");
    CHECK_EQ(90.0f, full.rotation.y);
    CHECK_EQ(3.0f, full.offset.z);
    CHECK(full.fit == ModelFit::Box);
    CHECK(full.align == ModelAlign::Centre);
    CHECK_EQ(static_cast<std::size_t>(3), full.frames.size());
    CHECK_EQ(2, full.frames[0]);
    CHECK_EQ(4, full.frames[2]);
    CHECK_EQ(static_cast<std::size_t>(1), full.frame_models.size());
    CHECK_EQ(std::string("open"), full.frame_models[0].model);
    CHECK_EQ(static_cast<std::size_t>(2), full.frame_models[0].frames.size());
    CHECK(full.frame_models[0].covers(1));
    CHECK(!full.frame_models[0].covers(2));

    const ModelSidecar all = ModelSidecar::parse(R"({"frames":"all"})");
    CHECK(all.all_frames);
    CHECK(all.frames.empty());

    CHECK_THROWS(ModelSidecar::parse(R"({"fit":"sideways"})"));
    CHECK_THROWS(ModelSidecar::parse(R"({"align":"top"})"));
    CHECK_THROWS(ModelSidecar::parse(R"({"scale":0})"));
    CHECK_THROWS(ModelSidecar::parse(R"({"unknown":1})"));
    CHECK_THROWS(ModelSidecar::parse(R"({"rotation":[1,2]})"));
    CHECK_THROWS(ModelSidecar::parse(R"({"frameModels":[{"frames":"0"}]})"));
    CHECK_THROWS(ModelSidecar::parse(
        R"({"frameModels":[{"model":"a.glb","frames":"0"}]})"));

    retroeng::GltfModel unit;
    retroeng::GltfPrimitive primitive;
    primitive.positions = {{-0.5f, 0.0f, -0.5f},
                           {0.5f, 0.0f, 0.5f},
                           {0.5f, 2.0f, 0.5f}};
    primitive.indices = {0, 1, 2};
    unit.primitives.push_back(primitive);
    const std::pair<retroeng::Vec3, retroeng::Vec3> dos{
        {-0.5f, 0.0f, -0.5f}, {0.5f, 2.0f, 0.5f}};

    // The same box: no change at all.
    const retroeng::Mat4 same = ModelSidecar::parse("{}").placement(unit, dos);
    CHECK(near(retroeng::transform(retroeng::Vec3{0.0f, 0.0f, 0.0f}, same),
               retroeng::Vec3{0.0f, 0.0f, 0.0f}));
    CHECK(near(retroeng::transform(retroeng::Vec3{0.0f, 2.0f, 0.0f}, same),
               retroeng::Vec3{0.0f, 2.0f, 0.0f}));

    // A quarter turn about Y: +X becomes -Z (the box's height still fits).
    const retroeng::Mat4 turned =
        ModelSidecar::parse(R"({"rotation":[0,90,0]})").placement(unit, dos);
    CHECK(near(retroeng::transform(retroeng::Vec3{1.0f, 0.0f, 0.0f}, turned),
               retroeng::Vec3{0.0f, 0.0f, -1.0f}));

    // No fit: scale alone (world units per glTF unit).
    const retroeng::Mat4 scaled =
        ModelSidecar::parse(R"({"fit":"none","scale":2})").placement(unit, dos);
    CHECK(near(retroeng::transform(retroeng::Vec3{1.0f, 0.0f, 0.0f}, scaled),
               retroeng::Vec3{2.0f, 0.0f, 0.0f}));
}

// --------------------------------------------------------- SpriteModels

void sprite_models_test() {
    int sprite = 0;
    CHECK(SpriteModels::try_key("214/007", sprite));
    CHECK_EQ(27399, sprite);
    CHECK_EQ(std::string("214/007"), SpriteModels::key_of(sprite));

    CHECK(SpriteModels::try_key("214/7", sprite));
    CHECK_EQ(27399, sprite);

    CHECK(SpriteModels::try_key("200/002", sprite));
    CHECK_EQ(25602, sprite);
    CHECK_EQ(std::string("200/002"), SpriteModels::key_of(sprite));

    for (const char* bad :
         {"214", "214/128", "x/1", "-1/2", "1/2/3", "", "/1", "1/"}) {
        CHECK(!SpriteModels::try_key(bad, sprite));
    }

    SpriteModel model;
    model.box_min = retroeng::Vec3{-0.5f, 0.0f, -0.5f};
    model.box_max = retroeng::Vec3{0.5f, 2.0f, 0.5f};
    model.row.sprite = "1/1";
    model.row.model = "a.glb";

    // Scale 0: the model's height is the sprite's, on the sprite's foot.
    const retroeng::Vec3 foot{100.0f, 50.0f, -20.0f};
    const retroeng::Mat4 fitted = model.world(foot, 40.0f, 0.0f, 0);
    CHECK(near(retroeng::transform(retroeng::Vec3{0.0f, 0.0f, 0.0f}, fitted),
               foot));
    CHECK(near(retroeng::transform(retroeng::Vec3{0.0f, 2.0f, 0.0f}, fitted),
               retroeng::Vec3{100.0f, 90.0f, -20.0f}));

    // Scale, yaw and spin: seed 0 staggers nothing.
    model.row.scale = 10;
    model.row.yaw = 90;
    model.row.spin = 90;
    model.row.bob = 4;
    model.row.offset_y = 3;
    const retroeng::Vec3 top{0.0f, 100.0f, 0.0f};
    const retroeng::Vec3 x{1.0f, 0.0f, 0.0f};
    CHECK(near(retroeng::transform(x, model.world(top, 40.0f, 0.0f, 0)),
               retroeng::Vec3{0.0f, 103.0f, -10.0f}));
    CHECK(near(retroeng::transform(x, model.world(top, 40.0f, 1.0f, 0)),
               retroeng::Vec3{-10.0f, 103.0f, 0.0f}));
    CHECK(near(retroeng::transform(retroeng::Vec3{0.0f, 0.0f, 0.0f},
                                   model.world(top, 40.0f, 0.5f, 0)),
               retroeng::Vec3{0.0f, 107.0f, 0.0f}));

    // Rows: later mods lay over earlier ones by sprite, in place.
    TempDir root;
    write_file(root.path() / "m0" / "tables" / "sprite_models.json",
               R"({"rows":[)"
               R"({"sprite":"214/007","model":"a.glb","scale":0,"yaw":0,"spin":0,"bob":0,"offsetY":0},)"
               R"({"sprite":"200/002","model":"b.glb","scale":0,"yaw":0,"spin":0,"bob":0,"offsetY":0}]})");
    write_file(root.path() / "m1" / "tables" / "sprite_models.json",
               R"({"rows":[)"
               R"({"sprite":"214/007","model":"c.glb","scale":2,"yaw":0,"spin":0,"bob":0,"offsetY":0}]})");
    retroeng::VirtualFileSystem rows_vfs;
    rows_vfs.mount(std::make_shared<retroeng::FolderMount>(
        (root.path() / "m0").string()));
    rows_vfs.mount(std::make_shared<retroeng::FolderMount>(
        (root.path() / "m1").string()));

    const std::vector<skynet::data::SpriteModelRow> rows =
        SpriteModels::rows(&rows_vfs);
    CHECK_EQ(static_cast<std::size_t>(2), rows.size());
    if (rows.size() == 2) {
        CHECK_EQ(std::string("c.glb"), rows[0].model);
        CHECK_EQ(2.0, rows[0].scale);
        CHECK_EQ(std::string("b.glb"), rows[1].model);
    }
    CHECK(SpriteModels::rows(nullptr).empty());

    write_file(root.path() / "m0" / "tables" / "sprite_models.json",
               R"({"rows":[{"sprite":"214/007","model":"a.glb"}]})");
    retroeng::VirtualFileSystem broken_vfs;
    broken_vfs.mount(std::make_shared<retroeng::FolderMount>(
        (root.path() / "m0").string()));
    // scale and the rest are required keys in the schema.
    CHECK_THROWS(SpriteModels::rows(&broken_vfs));
}

// ----------------------------------------------------------- ModContent

// A model's levels of detail read up to the first missing, sharing its
// surfaces (ModelLodLoadTests).
void model_lods_test() {
    const auto check = [](const std::vector<std::string>& files, int levels) {
        TempDir root;
        const std::filesystem::path models = root.path() / "m" / "models";
        write_raw(models / "PROP.glb", triangle_glb());
        for (const std::string& name : files) {
            write_raw(models / (name + ".glb"), triangle_glb());
        }

        ModContent::mount(root.path().string(), {"m"});
        const std::shared_ptr<const skynet::mods::ModelReplacement> prop =
            ModContent::model("PROP");
        CHECK(prop != nullptr);
        if (prop) {
            CHECK_EQ(static_cast<std::size_t>(levels), prop->lods.size());
            for (const auto& lod : prop->lods) {
                CHECK(lod != nullptr);
                if (lod) {
                    // The levels draw with the main model's surfaces.
                    CHECK_EQ(prop->surfaces.size(), lod->surfaces.size());
                    CHECK(lod->material_map.size() ==
                          lod->model.materials.size());
                }
            }
        }
        ModContent::unmount();
    };

    check({"PROP.lod1", "PROP.lod2"}, 2);
    // A gap ends the list: lod2 alone is no level at all.
    check({"PROP.lod2"}, 0);
    check({}, 0);
}

void mod_content_test() {
    // premultiply() on its own.
    {
        std::vector<std::uint8_t> straight{100, 50, 25, 128};
        ModContent::premultiply(MutableByteSpan(straight), false);
        CHECK_EQ(static_cast<std::uint8_t>(50), straight[0]);
        CHECK_EQ(static_cast<std::uint8_t>(25), straight[1]);
        CHECK_EQ(static_cast<std::uint8_t>(13), straight[2]);
        CHECK_EQ(static_cast<std::uint8_t>(128), straight[3]);

        std::vector<std::uint8_t> opaque{100, 50, 25, 128};
        ModContent::premultiply(MutableByteSpan(opaque), true);
        CHECK_EQ(static_cast<std::uint8_t>(100), opaque[0]);
        CHECK_EQ(static_cast<std::uint8_t>(50), opaque[1]);
        CHECK_EQ(static_cast<std::uint8_t>(25), opaque[2]);
        CHECK_EQ(static_cast<std::uint8_t>(255), opaque[3]);
    }

    TempDir root;
    const std::filesystem::path mod = root.path() / "m";
    write_raw(mod / "textures" / "TEXTURE.001" / "002.png",
              png_rgba(1, 1, {100, 50, 25, 128}));
    write_raw(mod / "textures" / "TEXTURE.001" / "002_n.png",
              png_rgba(1, 1, {128, 128, 255, 255}));
    write_raw(mod / "textures" / "TEXTURE.001" / "002_r.png",
              png_rgba(1, 1, {200, 200, 200, 255}));
    write_raw(mod / "textures" / "TEXTURE.001" / "003.png",
              png_rgba(1, 1, {200, 200, 200, 255}));
    // One flat colour, four texels a side, so DETAIL can halve or quarter it.
    std::vector<std::uint8_t> flat_tile;
    for (int i = 0; i < 16; ++i) {
        flat_tile.insert(flat_tile.end(), {40, 80, 120, 255});
    }
    write_raw(mod / "textures" / "TEXTURE.001" / "005.png",
              png_rgba(4, 4, flat_tile));
    write_raw(mod / "models" / "CRATE.glb", triangle_glb());
    write_raw(mod / "models" / "sprites" / "ok.glb", triangle_glb());
    write_file(mod / "tables" / "sprite_models.json",
               R"({"rows":[)"
               R"({"sprite":"214/004","model":"ok.glb","scale":0,"yaw":0,"spin":0,"bob":0,"offsetY":0}]})");

    ModContent::mount(root.path().string(), {"m"});
    const std::vector<std::string> enabled = ModContent::enabled();    CHECK_EQ(static_cast<std::size_t>(1), enabled.size());
    CHECK_EQ(std::string("m"), enabled[0]);
    CHECK_EQ(std::string("m"), ModContent::tables_from()[0]);
    CHECK(ModContent::has_textures());
    CHECK(ModContent::has_models());
    CHECK(ModContent::has_tables());
    CHECK(ModContent::files() != nullptr);

    CHECK_EQ(std::string("textures/TEXTURE.001/002.png"),
             ModContent::texture_path(1, 2));
    CHECK_EQ(std::string("textures/TEXTURE.001/002_n.png"),
             ModContent::relief_path(1, 2, ModContent::normal_suffix));
    CHECK_EQ(std::string("textures/TEXTURE.001/002_r.png"),
             ModContent::relief_path(1, 2, ModContent::roughness_suffix));

    ModContent::prefetch({{1, 2, false}, {1, 3, false}, {1, 2, true}});

    const std::shared_ptr<const skynet::mods::HdTexture> texture =
        ModContent::texture(1, 2, false);
    CHECK(texture != nullptr);
    if (texture) {
        CHECK_EQ(1, texture->width);
        CHECK_EQ(1, texture->height);
        CHECK_EQ(static_cast<std::size_t>(4), texture->rgba.size());
        CHECK_EQ(static_cast<std::uint8_t>(50), texture->rgba[0]);
        CHECK_EQ(static_cast<std::uint8_t>(25), texture->rgba[1]);
        CHECK_EQ(static_cast<std::uint8_t>(13), texture->rgba[2]);
        CHECK_EQ(static_cast<std::uint8_t>(128), texture->rgba[3]);
        CHECK_EQ(static_cast<std::size_t>(4), texture->relief.size());
        CHECK_EQ(static_cast<std::uint8_t>(255), texture->relief[2]);
        CHECK_EQ(static_cast<std::uint8_t>(200), texture->relief[3]);
    }

    // The opaque face ignores the stored alpha (index 0's colour shows).
    const std::shared_ptr<const skynet::mods::HdTexture> opaque =
        ModContent::texture(1, 2, true);
    CHECK(opaque != nullptr);
    if (opaque) {
        CHECK_EQ(static_cast<std::uint8_t>(100), opaque->rgba[0]);
        CHECK_EQ(static_cast<std::uint8_t>(50), opaque->rgba[1]);
        CHECK_EQ(static_cast<std::uint8_t>(25), opaque->rgba[2]);
        CHECK_EQ(static_cast<std::uint8_t>(255), opaque->rgba[3]);
    }

    // Without relief maps the layer is empty.
    const std::shared_ptr<const skynet::mods::HdTexture> plain =
        ModContent::texture(1, 3, false);
    CHECK(plain != nullptr);
    if (plain) {
        CHECK(plain->relief.empty());
        CHECK_EQ(static_cast<std::uint8_t>(200), plain->rgba[0]);
    }
    CHECK(ModContent::texture(1, 4, false) == nullptr);

    const std::shared_ptr<const skynet::mods::ModelReplacement> crate =
        ModContent::model("CRATE");
    CHECK(crate != nullptr);
    if (crate) {
        CHECK_EQ(1, crate->model.triangles());
        CHECK_EQ(static_cast<std::size_t>(1), crate->surfaces.size());
        CHECK(crate->sidecar.fit == ModelFit::Height);
    }
    CHECK(ModContent::model("MISSING") == nullptr);
    // models/sprites/ is the sprite models' folder, not a replacement of OK.3D.
    CHECK(ModContent::model("ok") == nullptr);

    // The table's sprite draws as a model in the enhanced look only.
    const int armour = 214 << 7 | 4;
    const std::shared_ptr<const SpriteModel> drawn =
        SpriteModels::drawn(armour, Look::Enhanced);
    CHECK(drawn != nullptr);
    if (drawn) {
        CHECK(drawn->static_model != nullptr);
        CHECK(drawn->animated == nullptr);
        CHECK_EQ(std::string("ok.glb"), drawn->row.model);
        CHECK(near(drawn->box_min, retroeng::Vec3{-0.5f, 0.0f, -0.5f}));
        CHECK(near(drawn->box_max, retroeng::Vec3{0.5f, 2.0f, 0.5f}));
    }
    CHECK(SpriteModels::drawn(armour, Look::Original) == nullptr);
    CHECK(SpriteModels::drawn(200 << 7 | 2, Look::Enhanced) == nullptr);

    // DETAIL's HD size: the same image decoded at a quarter of each side at
    // LOW, and back at full size once DETAIL is HIGH again.
    CHECK(ModContent::detail() == skynet::Detail::High);
    {
        const std::shared_ptr<const skynet::mods::HdTexture> full =
            ModContent::texture(1, 5, false, 1);
        CHECK(full != nullptr);
        if (full) {
            CHECK_EQ(4, full->width);
            CHECK_EQ(4, full->height);
            CHECK_EQ(std::uint8_t{40}, full->rgba[0]);
        }

        ModContent::use_detail(skynet::Detail::Low);
        CHECK(ModContent::detail() == skynet::Detail::Low);
        const std::shared_ptr<const skynet::mods::HdTexture> small =
            ModContent::texture(1, 5, false, 1);
        CHECK(small != nullptr);
        if (small) {
            CHECK_EQ(1, small->width);
            CHECK_EQ(1, small->height);
            // The average of 16 identical texels: the bytes back, give or take
            // the sRGB table's granularity.
            CHECK(std::abs(static_cast<int>(small->rgba[0]) - 40) <= 1);
            CHECK(std::abs(static_cast<int>(small->rgba[1]) - 80) <= 1);
            CHECK(std::abs(static_cast<int>(small->rgba[2]) - 120) <= 1);
        }

        // Back to HIGH: the next map decodes at full size again.
        ModContent::use_detail(skynet::Detail::High);
        CHECK(ModContent::detail() == skynet::Detail::High);
    }

    ModContent::unmount();
    CHECK(ModContent::enabled().empty());
    CHECK(ModContent::tables_from().empty());
    CHECK(ModContent::files() == nullptr);
    CHECK(!ModContent::has_textures());
    CHECK(!ModContent::has_models());
    CHECK(!ModContent::has_tables());
}

/// A mission file's JSON naming one instance, made by the generator's builder.
std::string mission_json(GameKind game, int number, int map) {
    retroeng::WorldStart start;
    start.instance = MissionFile::default_id(map);
    std::vector<retroeng::WorldInstance> instances = {
        retroeng::WorldInstance{MissionFile::default_id(map),
                                MissionFile::map_name(map),
                                MissionFile::map_name(map), std::nullopt, {}}};
    return MissionFile::create(game, number, std::nullopt, PlayerMode::Foot,
                               std::nullopt, std::nullopt, start,
                               std::move(instances), {}, "", {}, nullptr)
        .to_json();
}

void mod_missions_test() {
    TempDir root;
    const std::filesystem::path mod = root.path() / "m";
    write_file(mod / "missions" / "M20.json",
               mission_json(GameKind::SkyNet, 20, 720));
    write_file(mod / "missions" / "M21.json",
               mission_json(GameKind::FutureShock, 21, 21));
    // The table's own numbers replace through the block store, not here.
    write_file(mod / "missions" / "M01.json",
               mission_json(GameKind::SkyNet, 1, 210));
    // A file whose number is not its name's.
    write_file(mod / "missions" / "M30.json",
               mission_json(GameKind::SkyNet, 31, 730));
    // Files that are not mission files at all.
    write_file(mod / "missions" / "notes.txt", "not a mission");
    write_file(mod / "missions" / "M40.json", "{ not json");
    write_file(mod / "briefings" / "720.TXT", "[M1]\nkill all\n");

    CHECK(ModMissions::for_game(GameKind::SkyNet).empty());
    CHECK(!ModMissions::briefing("720.TXT").has_value());
    CHECK_EQ(std::size_t{8},
             MissionTable::playable(GameKind::SkyNet).missions().size());

    ModContent::mount(root.path().string(), {"m"});
    const std::vector<skynet::missions::Mission> added =
        ModMissions::for_game(GameKind::SkyNet);
    CHECK_EQ(1u, added.size());
    if (!added.empty()) {
        CHECK_EQ(20, added[0].number);
        CHECK_EQ(720, added[0].start_map);
        CHECK(added[0].mode == PlayerMode::Foot);
    }
    CHECK_EQ(1u, ModMissions::for_game(GameKind::FutureShock).size());

    const MissionTable table = MissionTable::playable(GameKind::SkyNet);
    CHECK_EQ(std::size_t{9}, table.missions().size());
    CHECK(table.by_number(1).has_value());
    CHECK(table.by_number(20).has_value());
    CHECK(!table.by_number(21).has_value());

    const std::shared_ptr<MissionFile> file =
        ModMissions::file(GameKind::SkyNet, 20);
    CHECK(file != nullptr);
    if (file) {
        CHECK_EQ(20, file->number());
        CHECK_EQ(GameKind::SkyNet, file->game());
    }
    CHECK(ModMissions::file(GameKind::FutureShock, 20) == nullptr);
    CHECK_EQ(std::string("briefings/720.TXT"),
             ModMissions::briefing_path("720.TXT"));
    const std::optional<std::vector<std::uint8_t>> briefing =
        ModMissions::briefing("720.TXT");
    CHECK(briefing.has_value());
    if (briefing) {
        CHECK_EQ(std::string("[M1]\nkill all\n"),
                 std::string(reinterpret_cast<const char*>(briefing->data()),
                             briefing->size()));
    }

    ModContent::unmount();
    CHECK(ModMissions::for_game(GameKind::SkyNet).empty());
    CHECK(!ModMissions::briefing("720.TXT").has_value());
    CHECK_EQ(std::size_t{8},
             MissionTable::playable(GameKind::SkyNet).missions().size());
}

}  // namespace

void view_model_sidecar_test() {
    using skynet::weapons::ViewModelModels;
    using skynet::weapons::ViewModelSidecar;

    // Every key optional: the defaults place the gun ahead and below the eye.
    const ViewModelSidecar rest = ViewModelSidecar::parse("{}");
    CHECK(near(rest.offset, retroeng::Vec3{6.0f, -9.0f, -24.0f}, 1e-5f));
    CHECK(std::abs(rest.min_light - 0.35f) < 1e-5f);
    CHECK(!rest.muzzle.has_value());

    const ViewModelSidecar set = ViewModelSidecar::parse(
        R"({"offset": [1, 2, -3], "scale": 2.5, "swing": 45,
             "offsetWide": [1, 4, -6], "pivot": [0, 1, 0],
             "muzzle": [0.5, 0.25, -8], "flashSize": 9,
             "minLight": 0.5, "comment": "x"})");
    CHECK(std::abs(set.offset.z + 3.0f) < 1e-5f);
    CHECK(std::abs(set.scale - 2.5f) < 1e-5f);
    CHECK(std::abs(set.swing - 45.0f) < 1e-5f);
    CHECK(set.offset_wide.has_value());
    CHECK(std::abs(set.muzzle->z + 8.0f) < 1e-5f);
    CHECK(std::abs(set.flash_size - 9.0f) < 1e-5f);
    CHECK(std::abs(set.min_light - 0.5f) < 1e-5f);

    // A bad value or an unknown key is refused (the DOS art stays).
    CHECK_THROWS(ViewModelSidecar::parse(R"({"scale": -1})"));
    CHECK_THROWS(ViewModelSidecar::parse(R"({"minLight": 2})"));
    CHECK_THROWS(ViewModelSidecar::parse(R"({"offset": [1, 2]})"));
    CHECK_THROWS(ViewModelSidecar::parse(R"({"nonsense": 1})"));

    // The view-models' file names: the weapons up to the motion detector, with
    // spaces as underscores; nothing for the detector, the thrown items or the
    // vehicles' guns.
    const std::optional<std::string> pipe = ViewModelModels::file_name(0);
    CHECK(pipe.has_value());
    if (pipe) {
        CHECK_EQ(std::string("PIPE"), *pipe);
    }
    CHECK(!ViewModelModels::file_name(13).has_value());
    CHECK(!ViewModelModels::file_name(20).has_value());
    CHECK(!ViewModelModels::file_name(-1).has_value());
}

void view_model_model_test() {
    using skynet::mods::ModContent;
    using skynet::weapons::ViewModelModels;

    // No mods: no 3D gun (the DOS art).
    ModContent::unmount();
    CHECK(ViewModelModels::drawn(0, true) == nullptr);

    TempDir root;
    const std::filesystem::path mod = root.path() / "m";
    write_raw(mod / "models" / "viewmodels" / "PIPE.glb", triangle_glb());
    write_file(mod / "models" / "viewmodels" / "PIPE.json",
               R"({"offset": [2, -4, -20], "muzzle": [0, 0, -6],
                   "flashSize": 8, "minLight": 0.4})");
    ModContent::mount(root.path().string(), {"m"});

    const std::shared_ptr<const skynet::weapons::ViewModelModel> model =
        ViewModelModels::drawn(0, true);
    CHECK(model != nullptr);
    if (model) {
        CHECK_EQ(0, model->record);
        CHECK(near(model->sidecar.offset, retroeng::Vec3{2.0f, -4.0f, -20.0f},
                   1e-5f));
        CHECK(model->sidecar.muzzle.has_value());
        CHECK(std::abs(model->sidecar.flash_size - 8.0f) < 1e-5f);
        // The three-corner fixture's box, in its own space.
        CHECK(model->box_max.x >= model->box_min.x);
        CHECK(model->model != nullptr);
        // The light floor is in its surfaces' emission now.
        if (model->model) {
            bool floored = false;
            for (const auto& surface : model->model->surfaces) {
                floored = floored ||
                          (surface.maps && surface.emission >= 1.0f);
            }
            CHECK(floored);
        }
    }

    // The original look keeps the DOS art, and a record without a model too.
    CHECK(ViewModelModels::drawn(0, false) == nullptr);
    CHECK(ViewModelModels::drawn(1, true) == nullptr);

    // A broken sidecar leaves the DOS art and is logged, not fatal.
    write_file(mod / "models" / "viewmodels" / "PIPE.json",
               R"({"nonsense": 1})");
    ModContent::mount(root.path().string(), {"m"});
    CHECK(ViewModelModels::drawn(0, true) == nullptr);
    ModContent::unmount();
}

TEST_SUITE("mods") {

TEST_CASE("mods: mod catalog test") {
    mod_catalog_test();
}

TEST_CASE("mods: mod maps test") {
    mod_maps_test();
}

TEST_CASE("mods: map terrains test") {
    map_terrains_test();
}

TEST_CASE("mods: map layer parse test") {
    map_layer_parse_test();
}

TEST_CASE("mods: map layer apply test") {
    map_layer_apply_test();
}

TEST_CASE("mods: map layers test") {
    map_layers_test();
}

TEST_CASE("mods: material table test") {
    material_table_test();
}

TEST_CASE("mods: materials test") {
    materials_test();
}

TEST_CASE("mods: relief maps test") {
    relief_maps_test();
}

TEST_CASE("mods: model sidecar test") {
    model_sidecar_test();
}

TEST_CASE("mods: model lods test") {
    model_lods_test();
}

TEST_CASE("mods: view model sidecar test") {
    view_model_sidecar_test();
}

TEST_CASE("mods: view model model test") {
    view_model_model_test();
}

TEST_CASE("mods: sprite models test") {
    sprite_models_test();
}

TEST_CASE("mods: mod content test") {
    mod_content_test();
}

TEST_CASE("mods: mod missions test") {
    mod_missions_test();
}

}  // TEST_SUITE

}  // namespace skynet_tests
