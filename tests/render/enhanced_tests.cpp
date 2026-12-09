#include "support/test_support.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <random>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "retroeng/core/json.h"
#include "retroeng/core/log.h"
#include "retroeng/core/math.h"
#include "retroeng/core/mounts.h"
#include "retroeng/core/virtual_file_system.h"
#include "retroeng/physics/collision_world.h"
#include "retroeng/render/lights.h"
#include "retroeng/render/point_light.h"
#include "retroeng/render/srgb.h"
#include "data/game_tables.h"
#include "formats/game_data.h"
#include "formats/map_file.h"
#include "formats/model3d.h"
#include "formats/palette.h"
#include "render/enhanced/atmosphere.h"
#include "render/enhanced/effect_table.h"
#include "world/lights/emissive_lamps.h"
#include "render/enhanced/fire_flames.h"
#include "render/enhanced/effect_preview.h"
#include "render/enhanced/enhanced_effects.h"
#include "render/enhanced/impact_effects.h"
#include "render/enhanced/look_lighting.h"
#include "render/enhanced/game_lights.h"
#include "world/lights/level_lights.h"
#include "world/lights/lamp_spots.h"
#include "render/enhanced/light_gather.h"
#include "world/lights/mast_lamps.h"
#include "render/enhanced/shot_lights.h"
#include "render/level.h"
#include "assets/mods/mod_content.h"
#include "gameplay/weapons/projectile.h"
#include "gameplay/weapons/weapon_data.h"
#include "gameplay/weapons/weapon_system.h"
#include "assets/fire_sprites.h"

namespace skynet_tests {

using retroeng::Vec2;
using retroeng::Vec3;
using retroeng::Vec4;
using retroeng::render::light_falloff::energy_at_ref;
using skynet::data::EffectRow;
using skynet::lights::LampKind;
using skynet::lights::MastLamps;
using skynet::lights::FireSprite;
using skynet::lights::LampLight;
using skynet::lights::LampOverride;
using skynet::lights::LampSpots;
using skynet::lights::EmissiveLamps;
using skynet::lights::EmissiveMesh;
using skynet::lights::EmissiveSurface;
using skynet::lights::LitMask;
using skynet::lights::LightStates;
using skynet::lights::LevelLights;
using skynet::lights::MapLight;
using skynet::data::GameTables;
using skynet::formats::GameData;
using skynet::formats::MapEntity;
using skynet::formats::MapFile;
using skynet::formats::Model3D;
using skynet::formats::Palette;
using skynet::formats::TextureBank;
using skynet::formats::TextureRecord;
using skynet::formats::WldTerrain;
using retroeng::render::FogBeyond;
using retroeng::render::Lighting;
using retroeng::render::PointLight;
using retroeng::render::ShadowQuality;
using skynet::Level;
using skynet::ParticleLevel;
using skynet::ReliefLevel;
using skynet::mods::ModContent;
using skynet::weapons::AmmoFamily;
using skynet::weapons::AmmoRecord;
using skynet::weapons::Effect;
using skynet::weapons::ImpactFlash;
using skynet::weapons::Projectile;
using skynet::weapons::WeaponRecord;
using skynet::weapons::WeaponSystem;
using skynet::weapons::WeaponTable;
using namespace skynet::enhanced;

namespace {

/// A throw-away folder under the system temp directory, removed when the test
/// ends.
class TempDir {
public:
    TempDir() {
        static std::atomic<int> counter{0};
        path_ = std::filesystem::temp_directory_path() /
                ("skynet_enhanced_" +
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

/// The installed game's own data, when SKYNET_TEST_DATA names its folder.
std::optional<std::string> game_data_dir() {
#if defined(_MSC_VER)
    char* value = nullptr;
    std::size_t length = 0;
    if (_dupenv_s(&value, &length, "SKYNET_TEST_DATA") == 0 &&
        value != nullptr) {
        std::string out(value);
        std::free(value);
        return out;
    }
#else
    if (const char* value = std::getenv("SKYNET_TEST_DATA")) {
        return std::string(value);
    }
#endif
    return std::nullopt;
}

void write_file(const std::filesystem::path& path, std::string_view text) {
    std::filesystem::create_directories(path.parent_path());
    std::ofstream stream(path, std::ios::binary);
    stream.write(text.data(), static_cast<std::streamsize>(text.size()));
}

std::shared_ptr<retroeng::VirtualFileSystem> mount_folder(
    const std::filesystem::path& dir) {
    auto mods = std::make_shared<retroeng::VirtualFileSystem>();
    mods->mount(
        std::make_shared<retroeng::FolderMount>(dir.string()), 0, "mod");
    return mods;
}

/// Puts the game tables' mods back to none when the test ends.
class ModsGuard {
public:
    explicit ModsGuard(std::shared_ptr<retroeng::VirtualFileSystem> mods) {
        GameTables::set_mods(std::move(mods));
    }
    ~ModsGuard() {
        GameTables::set_robot_resolver(nullptr);
        GameTables::set_mods(nullptr);
    }

    ModsGuard(const ModsGuard&) = delete;
    ModsGuard& operator=(const ModsGuard&) = delete;
};

std::string effect_row_json(const std::string& effect, int low, int high,
                            double r = 1.0) {
    return "{\"effect\":\"" + effect +
           "\",\"low\":" + std::to_string(low) +
           ",\"high\":" + std::to_string(high) +
           ",\"life\":1.5,\"size\":2,\"speed\":1,\"rise\":1,\"spread\":1,"
           "\"gravity\":1,\"intensity\":1,\"flicker\":1,\"r\":" +
           std::to_string(r) + ",\"g\":1,\"b\":1}";
}

bool near(float a, float b) {
    const float d = a - b;
    return d > -1e-5f && d < 1e-5f;
}

void put_u32(std::vector<std::uint8_t>& bytes, std::uint32_t value) {
    for (int i = 0; i < 4; ++i) {
        bytes.push_back(static_cast<std::uint8_t>((value >> (8 * i)) & 0xFF));
    }
}

/// A MAP file with a 2 x 1 grid and no entities, as the shading tests build
/// one; `outdoor` sets the outdoor flag.
std::vector<std::uint8_t> empty_map_bytes(bool outdoor = false) {
    std::vector<std::uint8_t> bytes;
    put_u32(bytes, 0);
    put_u32(bytes, 2);
    put_u32(bytes, 1);
    put_u32(bytes, static_cast<std::uint32_t>(MapFile::grid_offset));
    put_u32(bytes, 0xFFFFFFFFu);
    bytes.resize(MapFile::defaults_head_offset);
    put_u32(bytes, 0);  // the per-name defaults list's head (none)
    bytes.resize(MapFile::outdoor_flag_offset);
    put_u32(bytes, outdoor ? 1u : 0u);  // MAP+9028: 1 = outdoor
    put_u32(bytes, 2);
    bytes.resize(MapFile::grid_offset);
    put_u32(bytes, 0);
    put_u32(bytes, 0);
    return bytes;
}

/// A variant-2 light at DOS (x, y, z).
MapEntity light_entity(int offset, int x, int y, int z, int intensity,
                       int enable) {
    MapEntity entity;
    entity.file_offset = offset;
    entity.flags = 2;
    entity.x = x;
    entity.y = y;
    entity.z = z;
    entity.light_intensity = intensity;
    entity.light_enable = enable;
    return entity;
}

/// A light act's state, as the behaviour would report it.
class FakeLights final : public LightStates {
public:
    bool tracked = true;
    bool lit = true;
    int word = 140;

    bool tracks(int) const override { return tracked; }
    bool on(int) const override { return lit; }
    int intensity(int) const override { return word; }
};

}  // namespace

TEST_SUITE("enhanced") {

TEST_CASE("enhanced: game data") {
    // The effects table: the game's own rows.
    {
        CHECK_EQ(std::size_t(11), EffectTable::names().size());
        CHECK_EQ(std::string("fire"), EffectTable::names().front());
        CHECK_EQ(std::string("sparks"), EffectTable::names().back());

        const EffectTable table = EffectTable::defaults();
        CHECK_EQ(std::size_t(11), table.all().size());

        const EffectRow& fire = table.at("FIRE");
        CHECK_EQ(3, fire.low);
        CHECK_EQ(5, fire.high);
        CHECK_EQ(0.0, fire.life);
        CHECK_EQ(1.0, fire.size);
        CHECK_EQ(Vec3::one(), EffectTable::tint(fire));
        CHECK_EQ(Vec3::one(), EffectTable::light(fire));

        CHECK_EQ(5, table.at("embers").low);
        CHECK_EQ(12, table.at("embers").high);
        CHECK_EQ(2.4, table.at("embers").life);
        CHECK_EQ(8, table.at("smoke").low);
        CHECK_EQ(6.0, table.at("smoke").life);
        CHECK_EQ(110, table.at("motes").low);
        CHECK_EQ(280, table.at("motes").high);
        CHECK_EQ(7, table.at("explosion").low);
        CHECK_EQ(0.85, table.at("explosion").life);
        CHECK_EQ(8, table.at("explosion_dust").low);
        CHECK_EQ(1.6, table.at("explosion_dust").life);
        CHECK_EQ(28, table.at("explosion_debris").high);
        CHECK_EQ(0.9, table.at("explosion_debris").life);
        CHECK_EQ(6, table.at("explosion_smoke").low);
        CHECK_EQ(4, table.at("impact_dust").low);
        CHECK_EQ(4, table.at("impact_sparks").low);
        CHECK_EQ(0.35, table.at("impact_sparks").life);
        CHECK_EQ(0, table.at("sparks").low);
        CHECK_EQ(2, table.at("sparks").high);
        CHECK_EQ(0.45, table.at("sparks").life);

        CHECK_EQ(0, EffectTable::count(fire, ParticleLevel::Off));
        CHECK_EQ(3, EffectTable::count(fire, ParticleLevel::Low));
        CHECK_EQ(5, EffectTable::count(fire, ParticleLevel::High));
        CHECK_EQ(0, EffectTable::count(table.at("sparks"),
                                       ParticleLevel::Low));

        // What an effect reads, in the table's order.
        const auto& fire_reads = EffectTable::reads("fire");
        CHECK_EQ(std::size_t(10), fire_reads.size());
        CHECK_EQ(std::string("low"), fire_reads.front());
        CHECK_EQ(std::string("flicker"), fire_reads[5]);
        CHECK_EQ(std::string("b"), fire_reads.back());
        CHECK(std::find(fire_reads.begin(), fire_reads.end(), "life") ==
              fire_reads.end());
        CHECK_EQ(std::size_t(10), EffectTable::reads("SPARKS").size());
        CHECK_EQ(std::string("low"), EffectTable::reads("sparks").front());

        CHECK_THROWS(table.at("snow"));
        CHECK_THROWS(EffectTable::reads("snow"));

        // A preview replaces one row, case-insensitively, and leaves the table
        // it came from alone.
        EffectRow changed = table.at("fire");
        changed.low = 9;
        changed.intensity = 2.0;
        changed.r = 0.5;
        const EffectTable preview = table.with(changed);
        CHECK_EQ(std::size_t(11), preview.all().size());
        CHECK_EQ(9, preview.at("fire").low);
        CHECK_EQ(Vec3(0.5f, 1.0f, 1.0f), EffectTable::tint(changed));
        CHECK_EQ(Vec3(1.0f, 2.0f, 2.0f), EffectTable::light(changed));
        CHECK_EQ(3, table.at("fire").low);

        EffectRow unknown;
        unknown.effect = "snow";
        CHECK_THROWS(table.with(unknown));

        CHECK(EffectTable::of(nullptr).at("fire") == fire);

        const auto base = EffectTable::base();
        CHECK_EQ(std::string("effects"), base.table);
        CHECK_EQ(std::string("mod rule"), base.source);
        CHECK_EQ(std::string("EffectTable"), base.tool);
        CHECK_EQ(std::size_t(11), base.rows.size());
    }

    // A mod's tables/effects.json replaces rows by name and the table follows
    // the mounted mods.
    {
        const TempDir root;
        write_file(root.path() / "tables" / "effects.json",
                   "{\"rows\":[" + effect_row_json("FIRE", 1, 2, 0.5) + "]}");
        const auto mods = mount_folder(root.path());

        const EffectTable table = EffectTable::of(mods.get());
        CHECK_EQ(std::size_t(11), table.all().size());
        CHECK_EQ(1, table.at("fire").low);
        CHECK_EQ(2, table.at("fire").high);
        CHECK_EQ(0.5, table.at("fire").r);
        CHECK_EQ(8, table.at("smoke").low);

        {
            const ModsGuard guard(mods);
            CHECK_EQ(1, EffectTable::current().at("fire").low);
        }
        CHECK_EQ(3, EffectTable::current().at("fire").low);
    }

    // A file that does not read is left out: current() keeps the game's rows.
    {
        const TempDir root;
        write_file(root.path() / "tables" / "effects.json", "{not json");
        const auto mods = mount_folder(root.path());
        CHECK_THROWS(EffectTable::rows(mods.get()));
        CHECK_THROWS(EffectTable::of(mods.get()));
        {
            const ModsGuard guard(mods);
            CHECK_EQ(3, EffectTable::current().at("fire").low);
        }
    }

    // A mod without tables/effects.json changes no effect: nothing logged.
    {
        const TempDir root;
        const auto mods = mount_folder(root.path());
        retroeng::LogRing ring(16);
        retroeng::Log::add_sink(&ring, retroeng::LogLevel::Info);
        {
            const ModsGuard guard(mods);
            CHECK_EQ(3, EffectTable::current().at("fire").low);
        }
        retroeng::Log::remove_sink(&ring);
        for (const std::string& line : ring.lines()) {
            CHECK(line.find("effects draw changed") == std::string::npos);
        }
    }

    // The shot lights' defaults: the class table, the ammo classes and the
    // laser colours.
    {
        const auto& classes = ShotLightTable::default_classes();
        CHECK(near(classes[0].radius, 250.0f));
        CHECK(near(classes[0].intensity, 0.45f));
        CHECK(near(classes[0].impact_radius, 140.0f));
        CHECK(near(classes[0].impact_intensity, 0.6f));
        CHECK(near(classes[0].impact_life, 0.08f));
        CHECK(near(classes[1].radius, 450.0f));
        CHECK(near(classes[1].impact_life, 0.12f));
        CHECK(near(classes[2].radius, 550.0f));
        CHECK(near(classes[2].impact_radius, 450.0f));
        // Each class reaches further and burns brighter than the one below.
        CHECK((classes[2].radius > classes[1].radius &&
               classes[1].radius > classes[0].radius));
        CHECK((classes[2].intensity > classes[1].intensity &&
               classes[1].intensity > classes[0].intensity));
        CHECK(ShotLightTable::default_table().robot_class() ==
              ShotClass::Heavy);

        const AmmoRecord hitscan(0, AmmoFamily::Hitscan, "", 0, -1, 20, 0, 0,
                                 -1, -1, 0, 0, 0, 0);
        const AmmoRecord hand(1, AmmoFamily::Bolt, "X.3D", 0, -1, 99, 0, 0, -1,
                              -1, 0, 0, 0, 0);
        const AmmoRecord heavy(2, AmmoFamily::Bolt, "X.3D", 0, -1, 100, 0, 0,
                               -1, -1, 0, 0, 0, 0);
        const AmmoRecord blast(3, AmmoFamily::Bolt, "X.3D", 0, -1, -50, 0, 0,
                               -1, -1, 0, 0, 0, 0);
        CHECK(ShotLightTable::class_of(hitscan) == ShotClass::Hand);
        CHECK(ShotLightTable::class_of(hand) == ShotClass::Hand);
        CHECK(ShotLightTable::class_of(heavy) == ShotClass::Heavy);
        CHECK(ShotLightTable::class_of(blast) == ShotClass::Vehicle);

        CHECK(ShotLightTable::laser_srgb("LASER1.3D") ==
              GameLights::laser_srgb());
        CHECK(ShotLightTable::laser_srgb("laser2.3d") ==
              GameLights::plasma_srgb());
        CHECK(ShotLightTable::laser_srgb("LASER3.3D") ==
              GameLights::robot_bolt_srgb());
        CHECK(!ShotLightTable::laser_srgb("ROCKET.3D").has_value());
    }

    // The default table's light for a shot: the laser's colour, its class's
    // reach and the robots' floor.
    {
        const ShotLightTable& table = ShotLightTable::default_table();
        const AmmoRecord laser1(6, AmmoFamily::Bolt, "LASER1.3D", 0, -1, 20, 0,
                                90, -1, -1, 0, 0, 0, 0);
        const std::optional<ShotLight> shot = table.for_ammo(laser1);
        CHECK(shot.has_value());
        if (shot) {
            CHECK(shot->colour == GameLights::laser());
            CHECK(near(shot->range, 250.0f));
            CHECK(near(shot->energy, energy_at_ref(0.45f)));
            CHECK(near(shot->impact_range, 140.0f));
            CHECK(near(shot->impact_energy, energy_at_ref(0.6f)));
            CHECK(near(shot->impact_life, 0.08f));
        }

        const AmmoRecord heavy_laser(7, AmmoFamily::Bolt, "LASER2.3D", 0, -1,
                                     120, 0, 90, -1, -1, 0, 0, 0, 0);
        const std::optional<ShotLight> heavy_shot = table.for_ammo(heavy_laser);
        CHECK(heavy_shot.has_value());
        if (heavy_shot) {
            CHECK(heavy_shot->colour == GameLights::plasma());
            CHECK(near(heavy_shot->range, 450.0f));
        }

        // A robot's shot lights at least the robots' class.
        const std::optional<ShotLight> robot_shot =
            table.for_ammo(laser1, true);
        CHECK(robot_shot.has_value());
        if (robot_shot) {
            CHECK(near(robot_shot->range, 450.0f));
            CHECK(near(robot_shot->impact_range, 300.0f));
        }

        // A rocket (not a laser, no row) has no light here.
        const AmmoRecord rocket(8, AmmoFamily::Bolt, "ROCKET.3D", 0, -1, 20, 0,
                                90, -1, -1, 0, 0, 0, 0);
        CHECK(!table.for_ammo(rocket).has_value());
        const AmmoRecord hitscan(9, AmmoFamily::Hitscan, "", 0, -1, 20, 0, 0,
                                 -1, -1, 0, 0, 0, 0);
        CHECK(!table.for_ammo(hitscan).has_value());
    }

    // lights/shots.json: class changes, the robot class, rows by ammo and
    // model, and a later row winning field by field.
    {
        const ShotLightTable parsed = ShotLightTable::parse(R"({
            "classes": {
                "hand": {"radius": 600, "intensity": 0.9, "impactLife": 0.15}
            },
            "robotClass": "vehicle",
            "shots": [
                {"ammo": 6, "model": "LASER1", "colour": [1, 0.3, 0.2],
                 "class": "hand", "radius": 700, "impactRadius": 500,
                 "impactIntensity": 2}
            ]
        })");
        CHECK(parsed.robot_class() == ShotClass::Vehicle);
        CHECK(near(parsed.class_light(ShotClass::Hand).radius, 600.0f));
        CHECK(near(parsed.class_light(ShotClass::Hand).intensity, 0.9f));
        CHECK(near(parsed.class_light(ShotClass::Hand).impact_radius, 140.0f));
        CHECK(near(parsed.class_light(ShotClass::Hand).impact_life, 0.15f));
        CHECK_EQ(std::size_t(1), parsed.entries().size());
        CHECK_EQ(6, *parsed.entries()[0].ammo);
        CHECK_EQ(std::string("LASER1"), *parsed.entries()[0].model);

        const AmmoRecord laser1(6, AmmoFamily::Bolt, "LASER1.3D", 0, -1, 20, 0,
                                90, -1, -1, 0, 0, 0, 0);
        const std::optional<ShotLight> shot = parsed.for_ammo(laser1);
        CHECK(shot.has_value());
        if (shot) {
            CHECK((shot->colour ==
                   LevelLights::linear(Vec3{1.0f, 0.3f, 0.2f})));
            CHECK(near(shot->range, 700.0f));
            CHECK(near(shot->energy, energy_at_ref(0.9f)));
            CHECK(near(shot->impact_range, 500.0f));
            CHECK(near(shot->impact_energy, energy_at_ref(2.0f)));
            CHECK(near(shot->impact_life, 0.15f));
        }

        // Both selectors must match: another ammo index keeps the class light.
        const AmmoRecord other(7, AmmoFamily::Bolt, "LASER1.3D", 0, -1, 20, 0,
                               90, -1, -1, 0, 0, 0, 0);
        const std::optional<ShotLight> other_shot = parsed.for_ammo(other);
        CHECK(other_shot.has_value());
        if (other_shot) {
            CHECK(near(other_shot->range, 600.0f));
            CHECK(other_shot->colour == GameLights::laser());
        }
        const std::optional<ShotLight> other_robot =
            parsed.for_ammo(other, true);
        CHECK(other_robot.has_value());
        if (other_robot) {
            CHECK(near(other_robot->range, 550.0f));
        }

        const ShotLightTable rows = ShotLightTable::parse(R"({"shots": [
            {"model": "ROCKET", "colour": [1, 0.5, 0.25], "radius": 900},
            {"model": "ROCKET", "radius": 950}
        ]})");
        const AmmoRecord rocket(8, AmmoFamily::Bolt, "ROCKET1.3D", 0, -1, 20,
                                0, 90, -1, -1, 0, 0, 0, 0);
        const std::optional<ShotLight> rocket_shot = rows.for_ammo(rocket);
        CHECK(rocket_shot.has_value());
        if (rocket_shot) {
            CHECK(near(rocket_shot->range, 950.0f));
            CHECK((rocket_shot->colour ==
                   LevelLights::linear(Vec3{1.0f, 0.5f, 0.25f})));
        }
    }

    // A shots file that does not read throws.
    {
        CHECK_THROWS(ShotLightTable::parse(R"({"nope": 1})"));
        CHECK_THROWS(ShotLightTable::parse(R"({"classes": {"beam": {}}})"));
        CHECK_THROWS(ShotLightTable::parse(R"({"robotClass": "huge"})"));
        CHECK_THROWS(ShotLightTable::parse(R"({"shots": [{}]})"));
        CHECK_THROWS(ShotLightTable::parse(R"({"shots": [{"model": ""}]})"));
        CHECK_THROWS(
            ShotLightTable::parse(R"({"shots": [{"ammo": 1, "radius": -1}]})"));
        CHECK_THROWS(
            ShotLightTable::parse(R"({"shots": [{"ammo": 1, "colour": [1, 2]}]})"));
        CHECK_THROWS(
            ShotLightTable::parse(R"({"shots": [{"ammo": 1, "bogus": 2}]})"));
        CHECK_THROWS(
            ShotLightTable::parse(R"({"classes": {"hand": {"nope": 1}}})"));
    }

    // A mod's lights/shots.json is the current table; a file that does not read
    // is logged and the defaults stay.
    {
        const TempDir root;
        write_file(root.path() / "lights" / "shots.json",
                   R"({"robotClass": "vehicle"})");
        const auto mods = mount_folder(root.path());
        ModContent::mount(mods, std::nullopt, false);
        CHECK(ShotLightTable::current().robot_class() == ShotClass::Vehicle);
        ModContent::unmount();
        CHECK(ShotLightTable::current().robot_class() == ShotClass::Heavy);
    }
    {
        const TempDir root;
        write_file(root.path() / "lights" / "shots.json", "{not json");
        const auto mods = mount_folder(root.path());
        ModContent::mount(mods, std::nullopt, false);
        CHECK(ShotLightTable::current().robot_class() == ShotClass::Heavy);
        ModContent::unmount();
    }

    // The shots' own light: the colours, the flash, an explosion and a bolt.
    {
        const AmmoRecord laser1(6, AmmoFamily::Bolt, "LASER1.3D", 0, -1, 20, 0,
                                90, -1, -1, 0, 0, 0, 0);
        const AmmoRecord rocket(8, AmmoFamily::Bolt, "ROCKET.3D", 0, -1, -50, 0,
                                90, -1, -1, 0, 0, 0, 0);
        const AmmoRecord plain(9, AmmoFamily::Bolt, "MISSILE.3D", 0, -1, 20, 0,
                               90, -1, -1, 0, 0, 0, 0);
        const AmmoRecord lobbed(10, AmmoFamily::Gravity, "GREN.3D", 0, -1, -50,
                                0, 90, -1, -1, 0, 0, 0, 0);
        const AmmoRecord hitscan(0, AmmoFamily::Hitscan, "", 0, -1, 20, 0, 0,
                                 -1, -1, 0, 0, 0, 0);

        CHECK(GameLights::colour_of(nullptr) == GameLights::bullet());
        CHECK(GameLights::colour_of(&hitscan) == GameLights::bullet());
        CHECK(GameLights::colour_of(&laser1) == GameLights::laser());
        CHECK(GameLights::colour_of(&rocket) == GameLights::rocket());
        CHECK(GameLights::colour_of(&plain) == GameLights::rocket());
        CHECK(GameLights::colour_of(&plain, true) == GameLights::robot_bolt());
        CHECK(GameLights::colour_of(&lobbed) == GameLights::bullet());

        Effect flash;
        flash.position = Vec3{1.0f, 2.0f, 3.0f};
        flash.size = 18.0f;
        flash.life = WeaponSystem::flash_life;
        flash.ammo = &laser1;
        flash.bank = WeaponSystem::flash_bank;
        const retroeng::render::PointLight light =
            GameLights::flash_light(flash);
        CHECK(light.colour == GameLights::laser());
        CHECK(near(light.range, GameLights::flash_range));
        CHECK(near(light.energy, energy_at_ref(GameLights::flash_intensity)));
        flash.age = 0.04f;
        CHECK(near(GameLights::flash_light(flash).energy,
                   energy_at_ref(GameLights::flash_intensity * 0.5f)));

        Effect boom;
        boom.animated = true;
        boom.position = Vec3{0.0f, 0.0f, -500.0f};
        boom.size = 100.0f;
        boom.life = 1.0f;
        const retroeng::render::PointLight blast =
            GameLights::explosion_light(boom);
        CHECK(blast.colour == GameLights::explosion());
        CHECK(near(blast.range, GameLights::explosion_range_min));
        CHECK(near(blast.energy,
                   energy_at_ref(GameLights::explosion_intensity)));
        boom.age = 0.5f;  // frame 12 of 24
        CHECK(near(GameLights::explosion_light(boom).energy,
                   energy_at_ref(GameLights::explosion_intensity * 0.5f)));
        boom.age = 0.0f;
        boom.size = 400.0f;
        CHECK(near(GameLights::explosion_light(boom).range, 1000.0f));
    }

    // A bolt's light ramps over its first 260 units; lobbed bodies and hitscan
    // records have none, and a rocket falls back to GameLights' own light.
    {
        const WeaponRecord weapon(3, "LASER", 1, 1800, 0, 2, 0, 0, 0, -1, 0,
                                  1, -1, -1, 0, 0);
        const AmmoRecord laser1(6, AmmoFamily::Bolt, "LASER1.3D", 0, -1, 20, 0,
                                90, -1, -1, 0, 0, 0, 0);
        const AmmoRecord rocket(8, AmmoFamily::Bolt, "ROCKET.3D", 0, -1, -50, 0,
                                90, -1, -1, 0, 0, 0, 0);
        const AmmoRecord lobbed(10, AmmoFamily::Gravity, "GREN.3D", 0, -1, -50,
                                0, 90, -1, -1, 0, 0, 0, 0);
        const AmmoRecord hitscan(0, AmmoFamily::Hitscan, "", 0, -1, 20, 0, 0,
                                 -1, -1, 0, 0, 0, 0);
        const ShotLightTable& table = ShotLightTable::default_table();

        Projectile shot(weapon, laser1);
        shot.position = Vec3{1.0f, 2.0f, 3.0f};
        shot.velocity = Vec3{0.0f, 0.0f, 1800.0f};
        const std::optional<retroeng::render::PointLight> dark =
            GameLights::bolt_light(shot, &table);
        CHECK(dark.has_value());
        if (dark) {
            CHECK(near(dark->energy, 0.0f));
            CHECK(near(dark->range, 250.0f));
            CHECK(dark->colour == GameLights::laser());
        }
        shot.age = 260.0f / 1800.0f;
        const std::optional<retroeng::render::PointLight> lit =
            GameLights::bolt_light(shot, &table);
        CHECK(lit.has_value());
        if (lit) {
            CHECK(near(lit->energy, energy_at_ref(0.45f)));
        }
        shot.done = true;
        CHECK(!GameLights::bolt_light(shot, &table).has_value());

        Projectile grenade(weapon, lobbed);
        CHECK(!GameLights::bolt_light(grenade, &table).has_value());
        Projectile bullet(weapon, hitscan);
        CHECK(!GameLights::bolt_light(bullet, &table).has_value());

        Projectile rocket_shot(weapon, rocket);
        rocket_shot.velocity = Vec3{0.0f, 0.0f, 1200.0f};
        const std::optional<retroeng::render::PointLight> rocket_light =
            GameLights::bolt_light(rocket_shot, &table);
        CHECK(rocket_light.has_value());
        if (rocket_light) {
            CHECK(near(rocket_light->range, GameLights::bolt_range_min));
            CHECK(rocket_light->colour == GameLights::rocket());
            CHECK(near(rocket_light->energy, 0.0f));
        }
        rocket_shot.age = 300.0f / 1200.0f;
        const std::optional<retroeng::render::PointLight> rocket_lit =
            GameLights::bolt_light(rocket_shot, &table);
        CHECK(rocket_lit.has_value());
        if (rocket_lit) {
            CHECK(near(rocket_lit->energy,
                       energy_at_ref(GameLights::bolt_intensity)));
        }
    }

    // A bolt's impact flash: the table light, fading linearly over its life.
    {
        const AmmoRecord laser1(6, AmmoFamily::Bolt, "LASER1.3D", 0, -1, 20, 0,
                                90, -1, -1, 0, 0, 0, 0);
        const AmmoRecord rocket(8, AmmoFamily::Bolt, "ROCKET.3D", 0, -1, 20, 0,
                                90, -1, -1, 0, 0, 0, 0);
        const ShotLightTable& table = ShotLightTable::default_table();

        ImpactFlash flash;
        flash.at = Vec3{10.0f, 20.0f, 30.0f};
        flash.ammo = &laser1;
        flash.age = 0.04f;
        const std::optional<retroeng::render::PointLight> light =
            GameLights::impact_light(flash, &table);
        CHECK(light.has_value());
        if (light) {
            CHECK(light->colour == GameLights::laser());
            CHECK(near(light->range, 140.0f));
            CHECK(near(light->energy, energy_at_ref(0.6f) * 0.5f));
        }
        flash.age = 0.08f;
        CHECK(!GameLights::impact_light(flash, &table).has_value());

        ImpactFlash rocket_flash;
        rocket_flash.ammo = &rocket;
        CHECK(!GameLights::impact_light(rocket_flash, &table).has_value());
    }

    // The weapons' lights of a frame: an explosion's light among them.
    {
        const WeaponTable table = WeaponTable::shipped();
        retroeng::physics::CollisionWorld world;
        WeaponSystem weapons(table, world);
        std::vector<retroeng::render::PointLight> lights;
        GameLights::append(lights, weapons, &ShotLightTable::default_table());
        CHECK(lights.empty());

        weapons.explosion(Vec3{0.0f, 0.0f, -500.0f}, 358, 100.0f);
        GameLights::append(lights, weapons, &ShotLightTable::default_table());
        CHECK_EQ(std::size_t(1), lights.size());
        if (!lights.empty()) {
            CHECK(lights[0].energy > 0.0f);
            CHECK(lights[0].colour == GameLights::explosion());
        }
    }

    // The level's map lights: indoor and outdoor energy, range from the enable
    // word, and the behaviour's live state.
    {
        const std::optional<MapFile> base = MapFile::parse(empty_map_bytes());
        CHECK(base.has_value());
        if (base) {
            const MapFile map =
                base->with({light_entity(0x2000, 10, -20, 30, 140, 100)});
            const std::vector<MapLight> lights =
                LevelLights::map_lights_of(map);
            CHECK_EQ(std::size_t(1), lights.size());
            if (lights.size() == 1) {
                const MapLight& light = lights[0];
                CHECK_EQ(0x2000, light.offset);
                CHECK((light.position == Vec3{10.0f, 20.0f, -30.0f}));
                CHECK(light.colour == Vec3::one());
                CHECK(near(light.range, 1000.0f));
                CHECK(near(light.energy, energy_at_ref(0.3f)));
                CHECK_EQ(140, light.intensity_word);
                CHECK(light.starts_on);
                CHECK(light.heads.empty());

                CHECK(near(LevelLights::energy_now(light, nullptr),
                           energy_at_ref(0.3f)));
                FakeLights states;
                CHECK(near(LevelLights::energy_now(light, &states),
                           energy_at_ref(0.3f)));
                states.word = 70;
                CHECK(near(LevelLights::energy_now(light, &states),
                           energy_at_ref(0.3f) * 0.5f));
                states.word = 0;
                CHECK(near(LevelLights::energy_now(light, &states), 0.0f));
                states.word = 70;
                states.lit = false;
                CHECK(near(LevelLights::energy_now(light, &states), 0.0f));
                states.lit = true;
                states.tracked = false;
                CHECK(near(LevelLights::energy_now(light, &states),
                           energy_at_ref(0.3f)));

                // A record with no intensity word keeps its energy.
                MapLight unnamed = light;
                unnamed.intensity_word = 0;
                states.tracked = true;
                CHECK(near(LevelLights::energy_now(unnamed, &states),
                           energy_at_ref(0.3f)));

                std::vector<retroeng::render::PointLight> into;
                const LevelLights level(lights);
                level.append(into, 0.0f, nullptr);
                CHECK_EQ(std::size_t(1), into.size());
                if (!into.empty()) {
                    CHECK((into[0].position == light.position));
                    CHECK(near(into[0].range, 1000.0f));
                    CHECK(near(into[0].energy, energy_at_ref(0.3f)));
                }
            }
        }

        const std::optional<MapFile> outdoor_base =
            MapFile::parse(empty_map_bytes(true));
        CHECK(outdoor_base.has_value());
        if (outdoor_base) {
            const MapFile map =
                outdoor_base->with({light_entity(0x3000, 0, -10, 0, 140, -5)});
            const std::vector<MapLight> lights =
                LevelLights::map_lights_of(map);
            CHECK_EQ(std::size_t(1), lights.size());
            if (lights.size() == 1) {
                const MapLight& light = lights[0];
                CHECK((light.colour ==
                       LevelLights::linear(LevelLights::outdoor_lamp_srgb())));
                // 140 / 14 = 10, *0.35 = 3.5, clamped to 0.9.
                CHECK(near(light.energy, energy_at_ref(0.9f)));
                // |-5| * 10 = 50, clamped to 400.
                CHECK(near(light.range, 400.0f));
                CHECK(!light.starts_on);
                CHECK(near(LevelLights::energy_now(light, nullptr), 0.0f));

                std::vector<retroeng::render::PointLight> into;
                const LevelLights level(lights);
                level.append(into, 0.0f, nullptr);
                CHECK(into.empty());
            }
        }
    }

    // The frame's lights: importance, the drops and the order the renderer gets.
    {
        using retroeng::render::PointLight;
        CHECK(near(LightGather::importance(
                       PointLight{Vec3{0, 0, -100}, Vec3{1, 0.5f, 0.25f}, 100,
                                  3.0f},
                       Vec3{}),
                   0.03f));
        // Nearer than min_distance ranks as if it were that far.
        CHECK(near(LightGather::importance(
                       PointLight{Vec3{10, 0, 0}, Vec3{1, 1, 1}, 100, 1.0f},
                       Vec3{}),
                   1.0f / LightGather::min_distance));

        LightGather gather;
        gather.begin();
        CHECK((gather.finish(Vec3{}, 600.0f).empty()));
        CHECK_EQ(0, gather.over_budget());

        gather.all().push_back(PointLight{Vec3{0, 0, -100}, Vec3{1, 1, 1},
                                          100.0f, 1.0f});
        gather.all().push_back(PointLight{Vec3{0, 0, -200}, Vec3{1, 1, 1},
                                          100.0f, 1.0f});
        gather.all().push_back(PointLight{Vec3{0, 0, -50}, Vec3{1, 1, 1},
                                          100.0f, 0.0f});  // no energy
        gather.all().push_back(PointLight{Vec3{0, 0, -50}, Vec3{1, 1, 1},
                                          0.0f, 1.0f});  // no range
        gather.all().push_back(PointLight{Vec3{0, 0, -10000}, Vec3{1, 1, 1},
                                          100.0f, 1.0f});  // past reach
        // Its sphere just reaches: distance - range == reach stays.
        gather.all().push_back(PointLight{Vec3{0, 0, -700}, Vec3{1, 1, 1},
                                          100.0f, 0.5f});
        const std::vector<PointLight>& lights =
            gather.finish(Vec3{}, 600.0f);
        CHECK_EQ(std::size_t(3), lights.size());
        if (lights.size() == 3) {
            CHECK(near(lights[0].position.z, -100.0f));
            CHECK(near(lights[1].position.z, -200.0f));
            CHECK(near(lights[2].position.z, -700.0f));
        }
        CHECK_EQ(0, gather.over_budget());
        // The dropped sphere starts just past the reach.
        gather.all().pop_back();
        gather.finish(Vec3{}, 599.0f);
        CHECK_EQ(std::size_t(2), gather.lights().size());

        // A budget keeps the most important and counts the rest.
        const std::vector<PointLight>& kept =
            gather.finish(Vec3{}, 600.0f, 1);
        CHECK_EQ(std::size_t(1), kept.size());
        if (!kept.empty()) {
            CHECK(near(kept[0].position.z, -100.0f));
        }
        CHECK_EQ(1, gather.over_budget());

        // No budget at all, and a huge one is capped at the grid's.
        CHECK((gather.finish(Vec3{}, 600.0f, 0).empty()));
        CHECK_EQ(2, gather.over_budget());
        CHECK_EQ(std::size_t(2),
                 (gather.finish(Vec3{}, 600.0f, 100000).size()));
        CHECK_EQ(0, gather.over_budget());

        // begin() empties the list the frame adds to.
        gather.begin();
        CHECK(gather.all().empty());
    }

    // A Godot (sRGB) colour in linear light.
    {
        CHECK(near(LevelLights::linear(Vec3{0.5f, 1.0f, 0.0f}).x,
                   retroeng::render::srgb::to_linear(0.5f)));
        CHECK(near(LevelLights::linear(Vec3{0.5f, 1.0f, 0.0f}).y, 1.0f));
        CHECK(near(LevelLights::linear(Vec3{0.5f, 1.0f, 0.0f}).z, 0.0f));
    }

    // The enhanced look's light: the presets, their mood, the moon, the sun
    // found on the dusk dome, the billboard tint and the haze.
    {
        CHECK(LookLighting::preset_of(1, false) == LightPreset::Interior);
        CHECK(LookLighting::preset_of(1, true) == LightPreset::Night);
        CHECK(LookLighting::preset_of(250, true) == LightPreset::Dusk);
        CHECK(LookLighting::moon_light_direction() == -Level::moon_direction());

        // GitHub #62: the engine lights an enhanced billboard by the sun, its
        // shadow and the baked light at its card; the colour only tints (the
        // art's own, not an ambient). DOS's stays as is.
        {
            using retroeng::render::Material;
            using retroeng::render::SpriteLight;
            const Vec4 art{0.8f, 0.9f, 1.0f, 1.0f};
            const Material original(retroeng::render::TextureHandle{},
                                    retroeng::render::TextureHandle{}, art, 1,
                                    retroeng::render::RenderState{});
            const Material enhanced = LookLighting::sprite_material(
                original, skynet::Look::Enhanced);
            const Material classic = LookLighting::sprite_material(
                original, skynet::Look::Original);
            CHECK(enhanced.shading == retroeng::render::Shading::Sprite);
            CHECK(enhanced.sprite_light ==
                  (SpriteLight::Sun | SpriteLight::Probe));
            CHECK(enhanced.colour == art);
            CHECK(classic == original);
            CHECK(classic.sprite_light == SpriteLight::Tint);
        }

        CHECK(near(LookLighting::relief_of(ReliefLevel::Off).first, 0.0f));
        CHECK(near(LookLighting::relief_of(ReliefLevel::Off).second, 0.0f));
        CHECK(near(LookLighting::relief_of(ReliefLevel::Low).first, 1.0f));
        CHECK(near(LookLighting::relief_of(ReliefLevel::Medium).first, 1.6f));
        CHECK(near(LookLighting::relief_of(ReliefLevel::Medium).second, 1.8f));
        CHECK(near(LookLighting::relief_of(ReliefLevel::High).first, 2.5f));
        CHECK(near(LookLighting::relief_of(ReliefLevel::High).second, 3.0f));

        // Night: the moon's way, the dark blue hemisphere at the night mood,
        // stars round the moon, and the far clip as the shadows' reach.
        const Lighting night = LookLighting::for_preset(
            LightPreset::Night, std::nullopt, 4000.0f, 1.0f);
        CHECK(night.sun_direction == LookLighting::moon_light_direction());
        CHECK((night.sun == LookLighting::moon_light() * LookLighting::moon_mood));
        CHECK((night.sky ==
               LookLighting::night_sky() * LookLighting::night_ambient_mood));
        CHECK((night.ground == LookLighting::night_ground() *
                                   LookLighting::night_ambient_mood));
        CHECK(night.shadow_quality == ShadowQuality::High);
        CHECK(near(night.shadow_distance, LookLighting::shadow_distance));
        CHECK(near(night.glow, LookLighting::glow));
        CHECK(night.up == Vec3::unit_y());
        CHECK(near(night.exposure, LookLighting::exposure_mood));
        CHECK(near(night.shadow_reach, 4000.0f));
        CHECK(near(night.occlusion_radius, LookLighting::occlusion_radius));
        CHECK(near(night.occlusion_strength, Lighting{}.occlusion_strength));
        CHECK(near(night.glow_intensity, Lighting{}.glow_intensity));
        CHECK(night.stars.has_value());
        if (night.stars) {
            CHECK(near(night.stars->brightness,
                       LookLighting::star_brightness));
            CHECK(night.stars->up == Vec3::unit_y());
            CHECK(night.stars->avoid == Level::moon_direction());
            CHECK(near(night.stars->avoid_radius,
                       LookLighting::moon_clear_radius));
        }

        // Dusk: the warm sun the caller found, the dusk hemisphere at its own
        // mood, the options' shadows, ambient, occlusion and glow. No sun
        // given: the moon's way.
        const Vec3 sun{0.3f, 0.8f, -0.2f};
        const Lighting dusk = LookLighting::for_preset(
            LightPreset::Dusk, sun, 1000.0f, 2.0f, ShadowQuality::Low, 0.5f,
            false, false);
        CHECK(dusk.sun_direction == sun);
        CHECK((dusk.sun == LookLighting::dusk_sun_light() *
                              LookLighting::dusk_sun_mood));
        const float dusk_ambient = 0.5f * LookLighting::dusk_ambient_mood;
        CHECK((dusk.sky == LookLighting::dusk_sky() * dusk_ambient));
        CHECK((dusk.ground == LookLighting::dusk_ground() * dusk_ambient));
        CHECK(dusk.shadow_quality == ShadowQuality::Low);
        CHECK(near(dusk.exposure, 2.0f * LookLighting::exposure_mood));
        CHECK(near(dusk.shadow_reach, 1000.0f));
        CHECK(near(dusk.occlusion_strength, 0.0f));
        CHECK(near(dusk.glow, 0.0f));
        CHECK(near(dusk.glow_intensity, 0.0f));
        CHECK(!dusk.stars.has_value());
        CHECK(LookLighting::for_preset(LightPreset::Dusk, std::nullopt,
                                       1000.0f, 1.0f)
                  .sun_direction == LookLighting::moon_light_direction());

        // Interior: no sun, the indoor ambient at the interior mood; no sun's
        // cascades, the lamps' and the flash's shadows at the quality asked
        // (#17).
        const Lighting inside = LookLighting::for_preset(
            LightPreset::Interior, std::nullopt, 500.0f, 1.0f);
        CHECK(inside.sun_direction == -Vec3::unit_y());
        CHECK(inside.sun == Vec3::zero());
        CHECK((inside.sky ==
               LookLighting::indoor_ambient() *
                   LookLighting::interior_ambient_mood));
        CHECK((inside.ground == inside.sky));
        CHECK(inside.sun_shadows == retroeng::render::Shadows::Off);
        CHECK(inside.shadow_quality == ShadowQuality::High);
        CHECK(near(inside.shadow_reach, 500.0f));
        CHECK(near(inside.glow, LookLighting::glow));
        CHECK(!inside.stars.has_value());

        // A billboard takes the hemisphere at a face, as an sRGB tint.
        const Vec4 tint = LookLighting::sprite_tint(inside);
        const Vec3 face_light = (inside.sky + inside.ground) * 0.5f;
        CHECK(near(tint.x,
                   retroeng::render::srgb::from_linear_value(face_light.x)));
        CHECK(near(tint.y,
                   retroeng::render::srgb::from_linear_value(face_light.y)));
        CHECK(near(tint.z,
                   retroeng::render::srgb::from_linear_value(face_light.z)));
        CHECK(near(tint.w, 1.0f));

        // The sun's height is kept in the 15..60 degree band; a straight-down
        // direction has no heading and takes +x.
        constexpr float pi = 3.14159265358979323846f;
        const float sin15 = std::sin(15.0f * pi / 180.0f);
        const float cos15 = std::cos(15.0f * pi / 180.0f);
        const Vec3 low = LookLighting::clamp_elevation(Vec3{0.0f, 0.0f, -2.0f});
        CHECK(near(low.x, 0.0f));
        CHECK(near(low.y, sin15));
        CHECK(near(low.z, -cos15));
        const Vec3 flat = LookLighting::clamp_elevation(Vec3{0.0f, -1.0f, 0.0f});
        CHECK(near(flat.x, cos15));
        CHECK(near(flat.y, sin15));
        CHECK(near(flat.z, 0.0f));
        const float sin45 = std::sin(45.0f * pi / 180.0f);
        const float cos45 = std::cos(45.0f * pi / 180.0f);
        const float sin60 = std::sin(60.0f * pi / 180.0f);
        const float cos60 = std::cos(60.0f * pi / 180.0f);
        // A straight-up direction is clamped to 60 degrees, heading +x.
        const Vec3 high = LookLighting::clamp_elevation(Vec3{1.0f, 1.0f, 0.0f});
        CHECK(near(high.x, cos60));
        CHECK(near(high.y, sin60));
        CHECK(near(high.z, 0.0f));
        // Already in the band: the same direction back.
        const Vec3 kept =
            LookLighting::clamp_elevation(Vec3{cos45, sin45, 0.0f});
        CHECK(near(kept.x, cos45));
        CHECK(near(kept.y, sin45));
        CHECK(near(kept.z, 0.0f));
        const Vec3 kept_back =
            LookLighting::clamp_elevation(Vec3{0.0f, sin45, -cos45});
        CHECK(near(kept_back.x, 0.0f));
        CHECK(near(kept_back.y, sin45));
        CHECK(near(kept_back.z, -cos45));

        // The haze is the palette's haze colour.
        std::vector<std::uint8_t> rgb(768, 0);
        rgb[31 * 3] = 255;
        rgb[31 * 3 + 1] = 128;
        rgb[31 * 3 + 2] = 64;
        const std::optional<Palette> palette = Palette::parse(rgb);
        CHECK(palette.has_value());
        if (palette) {
            const Vec4 haze = LookLighting::haze_colour(*palette);
            CHECK(near(haze.x, 1.0f));
            CHECK(near(haze.y, 128.0f / 255.0f));
            CHECK(near(haze.z, 64.0f / 255.0f));
            CHECK(near(haze.w, 1.0f));
        }

        // On the installed game's dusk dome: the sun comes from the bright part
        // of its sky, kept in the band and pointing down from it.
        if (const std::optional<std::string> dir = game_data_dir()) {
            const std::unique_ptr<GameData> data = GameData::open(*dir);
            CHECK(data != nullptr);
            if (data) {
                const std::optional<Model3D> dome =
                    data->load_model("SKY_SKY.3D");
                const std::optional<Palette> game_palette =
                    data->load_palette();
                CHECK(dome.has_value());
                CHECK(game_palette.has_value());
                if (dome && game_palette) {
                    std::map<int, std::optional<TextureBank>> banks;
                    const auto record =
                        [&](int bank,
                            int index) -> const TextureRecord* {
                        auto it = banks.find(bank);
                        if (it == banks.end()) {
                            it = banks.emplace(bank,
                                               data->load_texture_bank(bank))
                                     .first;
                        }
                        if (!it->second || it->second->records().empty()) {
                            return nullptr;
                        }
                        const int last = static_cast<int>(
                            it->second->records().size()) - 1;
                        const int at =
                            std::clamp(index, 0, last);
                        return &it->second->records()[static_cast<std::size_t>(at)];
                    };
                    const std::optional<Vec3> sun_dir =
                        LookLighting::dusk_sun_direction(*dome, record,
                                                         *game_palette);
                    CHECK(sun_dir.has_value());
                    if (sun_dir) {
                        CHECK(near(sun_dir->length(), 1.0f));
                        const float elevation =
                            std::asin(std::clamp(-sun_dir->y, -1.0f, 1.0f)) *
                            180.0f / pi;
                        CHECK(elevation >= LookLighting::min_sun_elevation -
                                               0.01f);
                        CHECK(elevation <= LookLighting::max_sun_elevation +
                                               0.01f);
                    }
                }
            }
        }
    }

    // The lamps the DOS art is lit with: the fire table and its flicker, the
    // lit mask, sampling, the collected cells, the fires' lights and the
    // placement.
    {
        CHECK((EmissiveLamps::colour() == Vec3{1.0f, 0.94f, 0.84f}));
        CHECK((EmissiveLamps::fire_colour() == Vec3{1.0f, 0.58f, 0.22f}));
        CHECK_EQ(std::size_t(12), skynet::FireSprites::kinds().size());
        const auto flame = skynet::FireSprites::kinds().at(27653);
        CHECK(flame.first == skynet::FireKind::Flame);
        CHECK(near(flame.second, 1.0f));
        const auto camp = skynet::FireSprites::kinds().at(27906);
        CHECK(camp.first == skynet::FireKind::Camp);
        CHECK(near(camp.second, 0.9f));
        CHECK(skynet::FireSprites::kinds().at(26369).first ==
              skynet::FireKind::Barrel);
        CHECK(skynet::FireSprites::kinds().at(26627).first ==
              skynet::FireKind::Wreck);

        // Fires: the table's sprites and the full-bright ones DOS draws as a
        // flame; an ordinary sprite is no fire.
        CHECK(skynet::FireSprites::is_fire(27653));
        CHECK(skynet::FireSprites::is_fire(0x6000));  // 192/0, only full-bright
        CHECK(skynet::FireSprites::is_fire(0x6002));
        CHECK(!skynet::FireSprites::is_fire(27654));

        // The flicker: 0.82 at t=0 phase=0, and a fixed spread of phases.
        CHECK(near(EmissiveLamps::flicker_scale(0.0f, 0.0f), 0.82f));
        const float scale = EmissiveLamps::flicker_scale(1.7f, 2.1f);
        CHECK(scale >= 0.82f - 0.18f);
        CHECK(scale <= 0.82f + 0.18f);
        CHECK(near(EmissiveLamps::phase_of(0), 0.0f));
        constexpr float tau = 6.28318530717958647692f;
        // (uint)7 * 2654435761 wraps to 1401181143: 143/1000 of a turn.
        CHECK(near(EmissiveLamps::phase_of(7), 0.143f * tau));
        CHECK(EmissiveLamps::phase_of(7) >= 0.0f);
        CHECK(EmissiveLamps::phase_of(7) < tau);
        CHECK(near(EmissiveLamps::phase_of(12345),
                   static_cast<float>(static_cast<std::uint32_t>(12345) *
                                          2654435761u % 1000u) /
                           1000.0f * tau));

        // A lit mask's texel lookup wraps both ways.
        std::vector<bool> lit(50, false);
        lit[2 * 10 + 3] = true;
        const LitMask sample_mask(10, 5, lit, 10);
        CHECK(sample_mask.at(Vec2{0.35f, 0.45f}));
        CHECK(sample_mask.at(Vec2{1.35f, 0.45f}));
        CHECK(sample_mask.at(Vec2{-0.65f, 0.45f}));  // x = -6.5 -> -7 -> 3
        CHECK(!sample_mask.at(Vec2{0.45f, 0.45f}));

        // Sampling: 6 points a side 2 grid on a unit uv triangle; 406 (a side
        // 27, the clamp 14 per texture repeat, 2 here) on a Godot-sized scan.
        std::vector<Vec2> hits;
        CHECK_EQ(6, EmissiveLamps::lit_samples(
                        LitMask(10, 10, std::vector<bool>(100, true), 10),
                        Vec2{0.0f, 0.0f}, Vec2{1.0f, 0.0f}, Vec2{0.0f, 1.0f},
                        hits));
        CHECK_EQ(std::size_t(6), hits.size());
        CHECK(near(hits.front().x, 0.0f));
        CHECK_EQ(6, EmissiveLamps::lit_samples(
                        LitMask(10, 10, std::vector<bool>(100, false), 10),
                        Vec2{0.0f, 0.0f}, Vec2{1.0f, 0.0f}, Vec2{0.0f, 1.0f},
                        hits));
        CHECK(hits.empty());
        CHECK_EQ(406, EmissiveLamps::lit_samples(
                          LitMask(10, 10, std::vector<bool>(100, true), 96),
                          Vec2{0.0f, 0.0f}, Vec2{1.0f, 0.0f}, Vec2{0.0f, 1.0f},
                          hits));

        // One lit ceiling-facing triangle gives one lamp, `drop` down from the
        // lit part's centre, at the fixed colour and the range's floor.
        const auto flat_mask = [] {
            return LitMask(10, 10, std::vector<bool>(100, true), 10);
        };
        std::vector<Vec2> triangle_uvs{{0.0f, 0.0f}, {1.0f, 0.0f}, {0.0f, 1.0f}};
        EmissiveSurface one{flat_mask(), {}, {}, {}, {}, 1234};
        one.positions = {{0.0f, 0.0f, 0.0f},
                         {100.0f, 0.0f, 0.0f},
                         {0.0f, 0.0f, 100.0f}};
        one.uvs = triangle_uvs;
        one.normals = {{0.0f, -1.0f, 0.0f},
                       {0.0f, -1.0f, 0.0f},
                       {0.0f, -1.0f, 0.0f}};
        one.indices = {0, 1, 2};
        one.texture = 1234;
        EmissiveMesh mesh;
        mesh.world = retroeng::Mat4::identity();
        mesh.bounds_min = {0.0f, 0.0f, 0.0f};
        mesh.bounds_max = {0.0f, 100.0f, 0.0f};
        mesh.surfaces.push_back(one);
        mesh.model = "TEST";
        mesh.entity = 42;

        const std::vector<LampLight> lamps =
            EmissiveLamps::build({mesh});
        CHECK_EQ(std::size_t(1), lamps.size());
        if (!lamps.empty()) {
            const LampLight& lamp = lamps[0];
            CHECK(std::abs(lamp.position.x - 100.0f / 3.0f) < 0.01f);
            CHECK(std::abs(lamp.position.y + 60.0f) < 0.01f);
            CHECK(std::abs(lamp.position.z - 100.0f / 3.0f) < 0.01f);
            CHECK(lamp.colour == EmissiveLamps::colour());
            CHECK(near(lamp.range, EmissiveLamps::range_min));
            CHECK(near(lamp.energy,
                       energy_at_ref(EmissiveLamps::intensity_at_ref)));
            CHECK(!lamp.flicker);
            CHECK(!lamp.lifted);
            CHECK(near(lamp.coherence, 1.0f));
            CHECK((lamp.facing == Vec3{0.0f, -1.0f, 0.0f}));
            CHECK(lamp.model == "TEST");
            CHECK_EQ(42, lamp.entity);
            CHECK_EQ(1234, lamp.texture);
        }

        // A lit wall patch (facing sideways) is hung under its mesh's top,
        // dimmer.
        EmissiveMesh wall = mesh;
        wall.surfaces[0].normals = {{1.0f, 0.0f, 0.0f},
                                    {1.0f, 0.0f, 0.0f},
                                    {1.0f, 0.0f, 0.0f}};
        const std::vector<LampLight> wall_lamps =
            EmissiveLamps::build({wall});
        CHECK_EQ(std::size_t(1), wall_lamps.size());
        if (!wall_lamps.empty()) {
            CHECK(wall_lamps[0].lifted);
            CHECK(near(wall_lamps[0].position.y,
                       EmissiveLamps::top_y(wall) -
                           EmissiveLamps::ceiling_gap));
            CHECK(near(wall_lamps[0].energy,
                       energy_at_ref(EmissiveLamps::intensity_at_ref *
                                     EmissiveLamps::wall_scale)));
        }
        CHECK(near(EmissiveLamps::top_y(wall), 100.0f));
        CHECK(near(EmissiveLamps::top_y(EmissiveMesh{
                       retroeng::Mat4::create_translation(
                           Vec3{0.0f, 10.0f, 0.0f}),
                       {0.0f, 0.0f, 0.0f}, {0.0f, 100.0f, 0.0f}, {}, "", -1}),
                   110.0f));

        // max_lamps + 1 lit triangles in as many cells: the budget keeps the
        // brightest max_lamps, ties in cell order.
        EmissiveSurface many = one;
        many.positions.clear();
        many.uvs.clear();
        many.normals.clear();
        many.indices.clear();
        for (int k = 0; k <= EmissiveLamps::max_lamps; ++k) {
            const float x = static_cast<float>(k) * 2000.0f;
            many.positions.push_back({x, 0.0f, 0.0f});
            many.positions.push_back({x + 100.0f, 0.0f, 0.0f});
            many.positions.push_back({x, 0.0f, 100.0f});
            for (int corner = 0; corner < 3; ++corner) {
                many.uvs.push_back(triangle_uvs[static_cast<std::size_t>(corner)]);
                many.normals.push_back({0.0f, -1.0f, 0.0f});
            }
            const int at = k * 3;
            many.indices.push_back(at);
            many.indices.push_back(at + 1);
            many.indices.push_back(at + 2);
        }
        EmissiveMesh many_mesh;
        many_mesh.world = retroeng::Mat4::identity();
        many_mesh.surfaces.push_back(many);
        const std::vector<LampLight> capped =
            EmissiveLamps::build({many_mesh});
        CHECK_EQ(std::size_t(EmissiveLamps::max_lamps), capped.size());
        if (capped.size() == static_cast<std::size_t>(EmissiveLamps::max_lamps)) {
            CHECK(std::abs(capped.front().position.x - 100.0f / 3.0f) < 0.01f);
            CHECK(std::abs(capped.back().position.x -
                           (static_cast<float>(EmissiveLamps::max_lamps - 1) *
                                2000.0f +
                            100.0f / 3.0f)) < 1.0f);
        }

        // The fires' lights: kind-shaped height, intensity, range and phase.
        std::vector<FireSprite> fires{
            {27653, {0.0f, 10.0f, 0.0f}, 300.0f, 7},   // a flame
            {27904, {0.0f, 10.0f, 0.0f}, 100.0f, 1},   // a camp fire
            {26626, {0.0f, 10.0f, 0.0f}, 300.0f, 2},   // a barrel
            {27654, {0.0f, 10.0f, 0.0f}, 300.0f, 3},   // no fire
        };
        const std::vector<LampLight> fire_lamps = EmissiveLamps::fires(fires);
        CHECK_EQ(std::size_t(3), fire_lamps.size());
        if (fire_lamps.size() == 3) {
            CHECK(near(fire_lamps[0].position.y, 10.0f + 300.0f * 0.35f));
            CHECK(near(fire_lamps[0].range, 2400.0f));
            CHECK(near(fire_lamps[0].energy,
                       energy_at_ref(EmissiveLamps::fire_intensity_max)));
            CHECK(fire_lamps[0].flicker);
            CHECK(near(fire_lamps[0].phase, EmissiveLamps::phase_of(7)));
            CHECK(fire_lamps[0].colour == EmissiveLamps::fire_colour());
            // A camp fire is lower: h = 100 * 0.55 = 55.
            CHECK(near(fire_lamps[1].position.y, 10.0f + 55.0f * 0.35f));
            CHECK(near(fire_lamps[1].range, 500.0f));
            CHECK(near(fire_lamps[1].energy,
                       energy_at_ref(EmissiveLamps::fire_intensity_min)));
            // A barrel's flame starts up its side: base h * 0.55, then * 0.6.
            CHECK(near(fire_lamps[2].position.y,
                       10.0f + 300.0f * 0.55f + 180.0f * 0.35f));
            CHECK(near(fire_lamps[2].range, 180.0f * 9.0f));
        }

        // A mesh's placement: DOS's rotation in the port's axes, at
        // (x, -y, -z).
        MapEntity placed;
        placed.x = 100;
        placed.y = -50;
        placed.z = 200;
        placed.yaw = 512;  // a quarter turn
        const retroeng::Mat4 world = EmissiveLamps::placement_of(placed);
        const Vec3 origin = world.transform_point(Vec3{0.0f, 0.0f, 0.0f});
        CHECK(near(origin.x, 100.0f));
        CHECK(near(origin.y, 50.0f));
        CHECK(near(origin.z, -200.0f));
        const Vec3 turned = world.transform_point(Vec3{1.0f, 0.0f, 0.0f});
        CHECK(std::abs(turned.x - 100.0f) < 0.001f);
        CHECK(near(turned.y, 50.0f));
        CHECK(std::abs(turned.z + 201.0f) < 0.001f);

        // On the installed game's data: a fire sprite's height, the map's
        // fires and a model's emissive surfaces.
        if (const std::optional<std::string> dir = game_data_dir()) {
            const std::unique_ptr<GameData> data = GameData::open(*dir);
            CHECK(data != nullptr);
            if (data) {
                std::map<int, std::optional<TextureBank>> banks;
                const auto bank =
                    [&](int n) -> const TextureBank* {
                    auto it = banks.find(n);
                    if (it == banks.end()) {
                        it = banks.emplace(n, data->load_texture_bank(n)).first;
                    }
                    return it->second ? &*it->second : nullptr;
                };
                const std::optional<float> height =
                    EmissiveLamps::sprite_height(*data, 216, 5, bank);
                CHECK(height.has_value());
                if (height) {
                    CHECK(*height > 0.0f);
                }

                // An indoor map with one fire sprite: centred on the record's
                // Y (DOS 0x136f3f).
                if (const std::optional<MapFile> map =
                        MapFile::parse(empty_map_bytes())) {
                    MapEntity fire_entity;
                    fire_entity.flags = 3;  // variant 3, a sprite
                    fire_entity.x = 50;
                    fire_entity.y = -100;
                    fire_entity.z = 25;
                    fire_entity.sprite_index = 27653;
                    fire_entity.file_offset = 777;
                    const MapFile with_fire =
                        map->with({fire_entity});
                    CHECK(!with_fire.is_outdoor());
                    const std::vector<FireSprite> sprites =
                        EmissiveLamps::fire_sprites(*data, with_fire, 1, bank,
                                                    skynet::FireSprites::is_fire);
                    CHECK_EQ(std::size_t(1), sprites.size());
                    if (!sprites.empty()) {
                        CHECK_EQ(27653, sprites[0].sprite_index);
                        CHECK(near(sprites[0].base.x, 50.0f));
                        CHECK(near(sprites[0].base.y,
                                   100.0f - sprites[0].world_height / 2.0f));
                        CHECK(near(sprites[0].base.z, -25.0f));
                        CHECK_EQ(777, sprites[0].seed);
                        if (height) {
                            CHECK(near(sprites[0].world_height, *height));
                        }
                    }
                }

                // A model's surfaces: every face whose record has a mask;
                // indices stay in range and the bounds enclose the vertices.
                const std::optional<Model3D> dome =
                    data->load_model("SKY_SKY.3D");
                CHECK(dome.has_value());
                if (dome) {
                    const LitMask any_mask(
                        10, 10, std::vector<bool>(100, true), 10);
                    std::vector<int> asked;
                    const auto mask = [&](int) -> const LitMask* {
                        asked.push_back(1);
                        return &any_mask;
                    };
                    const std::optional<EmissiveMesh> emissive =
                        EmissiveLamps::from_model(
                            *dome, retroeng::Mat4::identity(), mask);
                    CHECK(emissive.has_value());
                    CHECK(!asked.empty());
                    if (emissive) {
                        CHECK(!emissive->surfaces.empty());
                        for (const EmissiveSurface& surface :
                             emissive->surfaces) {
                            CHECK_EQ(surface.positions.size(),
                                     surface.uvs.size());
                            CHECK_EQ(surface.positions.size(),
                                     surface.normals.size());
                            CHECK(!surface.indices.empty());
                            CHECK_EQ(std::size_t(0),
                                     surface.indices.size() % 3);
                            for (int index : surface.indices) {
                                CHECK(index >= 0);
                                CHECK(index < static_cast<int>(
                                                  surface.positions.size()));
                            }
                        }
                        CHECK(emissive->bounds_min.x <=
                              emissive->bounds_max.x);
                        CHECK(emissive->bounds_min.y <=
                              emissive->bounds_max.y);
                        CHECK(emissive->bounds_min.z <=
                              emissive->bounds_max.z);
                    }
                }
            }
        }
    }

    // Spot lights for the art lamps, and lights/lamps.json's overrides.
    {
        const auto cos_deg = [](float degrees) {
            return std::cos(degrees * 3.14159265358979323846f / 180.0f);
        };

        LampLight lamp;
        lamp.position = {10.0f, 20.0f, 30.0f};
        lamp.colour = EmissiveLamps::colour();
        lamp.range = 900.0f;
        lamp.energy = energy_at_ref(0.1f);
        lamp.coherence = 0.95f;
        lamp.facing = {0.0f, -1.0f, 0.0f};
        CHECK(LampSpots::is_spot(lamp));

        LampLight bulb = lamp;
        bulb.coherence = 0.5f;
        CHECK(!LampSpots::is_spot(bulb));
        bulb = lamp;
        bulb.facing = Vec3::zero();
        CHECK(!LampSpots::is_spot(bulb));
        bulb = lamp;
        bulb.flicker = true;
        CHECK(!LampSpots::is_spot(bulb));

        // A ceiling lamp: down, full to 45 and dark at 88.
        const PointLight ceiling = LampSpots::derive(lamp, Vec3{1.0f, 1.0f, 1.0f});
        CHECK(ceiling.is_spot());
        CHECK((ceiling.spot_direction == Vec3{0.0f, -1.0f, 0.0f}));
        CHECK(near(ceiling.spot_cos_inner, cos_deg(45.0f)));
        CHECK(near(ceiling.spot_cos_outer, cos_deg(88.0f)));
        CHECK((ceiling.position == lamp.position));
        CHECK((ceiling.colour == Vec3{1.0f, 1.0f, 1.0f}));
        CHECK(near(ceiling.range, 900.0f));
        CHECK(near(ceiling.energy, energy_at_ref(0.1f)));

        // A wall fitting: along the wall, full to 35 and dark at 85.
        LampLight wall = lamp;
        wall.facing = {1.0f, 0.0f, 0.0f};
        const PointLight wall_light = LampSpots::derive(wall, Vec3{1.0f, 1.0f, 1.0f});
        CHECK(wall_light.is_spot());
        CHECK(near(wall_light.spot_cos_inner, cos_deg(35.0f)));
        CHECK(near(wall_light.spot_cos_outer, cos_deg(85.0f)));

        // A bulb stays an omni light with the lamp's own place and light.
        const PointLight omni = LampSpots::derive(bulb, Vec3{0.5f, 0.5f, 0.5f});
        CHECK(!omni.is_spot());
        CHECK(near(omni.range, 900.0f));

        // Selectors: every given one must match; none matches every lamp.
        LampOverride all;
        CHECK(all.matches(210, 5, std::nullopt, -1));
        LampOverride by_map;
        by_map.map = 210;
        CHECK(by_map.matches(210, 5, std::nullopt, -1));
        CHECK(!by_map.matches(211, 5, std::nullopt, -1));
        LampOverride by_key;
        by_key.key = 12;
        CHECK(by_key.matches(1, 12, std::nullopt, -1));
        CHECK(!by_key.matches(1, 13, std::nullopt, -1));
        const std::optional<std::string> lamp_model = std::string("LAMP01");
        LampOverride by_model;
        by_model.model = "lamp01";
        CHECK(by_model.matches(1, 2, lamp_model, 7));
        CHECK(!by_model.matches(1, 2, std::nullopt, 7));
        LampOverride by_texture;
        by_texture.texture = 7;
        CHECK(by_texture.matches(1, 2, lamp_model, 7));
        CHECK(!by_texture.matches(1, 2, std::nullopt, 7));

        // The rows that apply, in order.
        LampOverride wrong_map;
        wrong_map.map = 211;
        const std::vector<LampOverride> applied =
            LampSpots::rows_for({by_map, wrong_map, by_key}, 210, 12,
                                std::nullopt, -1);
        CHECK_EQ(std::size_t(2), applied.size());
        if (applied.size() == 2) {
            CHECK(applied[0].map == 210);
            CHECK(applied[1].key == 12);
        }

        // A row's colour, intensity and range over the light's.
        const PointLight plain(Vec3{1.0f, 2.0f, 3.0f},
                               Vec3{0.5f, 0.5f, 0.5f}, 800.0f, 0.3f);
        LampOverride colour_row;
        colour_row.srgb = Vec3{1.0f, 0.5f, 0.0f};
        colour_row.intensity = 0.2f;
        colour_row.range = 1200.0f;
        const PointLight tinted = LampSpots::apply(plain, colour_row);
        CHECK((tinted.colour ==
               LevelLights::linear(Vec3{1.0f, 0.5f, 0.0f})));
        CHECK(near(tinted.energy, energy_at_ref(0.2f)));
        CHECK(near(tinted.range, 1200.0f));
        CHECK(!tinted.is_spot());

        // A forced spot takes the art's facing, else points down; the default
        // cone.
        LampOverride spot_row;
        spot_row.kind = LampKind::Spot;
        const PointLight forced =
            LampSpots::apply(plain, spot_row, Vec3{0.0f, -1.0f, 0.0f});
        CHECK(forced.is_spot());
        CHECK((forced.spot_direction == Vec3{0.0f, -1.0f, 0.0f}));
        CHECK(near(forced.spot_cos_inner, cos_deg(35.0f)));
        CHECK(near(forced.spot_cos_outer, cos_deg(75.0f)));
        CHECK((LampSpots::apply(plain, spot_row).spot_direction ==
               -Vec3::unit_y()));

        // A cone alone makes a spot; the inner angle stays under half of it.
        LampOverride cone_row;
        cone_row.cone = 60.0f;
        const PointLight coned =
            LampSpots::apply(plain, cone_row, Vec3{0.0f, 0.0f, 1.0f});
        CHECK(coned.is_spot());
        CHECK((coned.spot_direction == Vec3{0.0f, 0.0f, 1.0f}));
        CHECK(near(coned.spot_cos_inner, cos_deg(30.0f)));
        CHECK(near(coned.spot_cos_outer, cos_deg(60.0f)));

        // A spot kept as it is, and a row's omni turning it off.
        const PointLight existing =
            plain.as_spot(Vec3{0.0f, -1.0f, 0.0f}, 45.0f, 88.0f);
        LampOverride keep_spot;
        keep_spot.kind = LampKind::Spot;
        const PointLight kept = LampSpots::apply(existing, keep_spot);
        CHECK((kept.spot_direction == existing.spot_direction));
        CHECK(near(kept.spot_cos_inner, existing.spot_cos_inner));
        CHECK(near(kept.spot_cos_outer, existing.spot_cos_outer));
        LampOverride omni_row;
        omni_row.kind = LampKind::Omni;
        CHECK(!LampSpots::apply(existing, omni_row).is_spot());

        // The file: selectors, the texture word as a word or BANK/RECORD, the
        // model's suffix gone, the cone and the light.
        const std::vector<LampOverride> rows = LampSpots::parse(
            R"({"lamps": [
                 {"map": 210, "key": 12345, "model": "Lamp01.3D",
                  "texture": "216/5", "kind": "SPOT",
                  "direction": [0, -2, 0], "cone": 60, "inner": 30,
                  "colour": [1, 0.5, 0], "intensity": 0.12, "range": 900},
                 {"texture": 26626}
               ]})");
        CHECK_EQ(std::size_t(2), rows.size());
        if (rows.size() == 2) {
            CHECK(rows[0].map == 210);
            CHECK(rows[0].key == 12345);
            CHECK(rows[0].model == std::string("Lamp01"));
            CHECK(rows[0].texture == 27653);  // 216 << 7 | 5
            CHECK(rows[0].kind == LampKind::Spot);
            CHECK((rows[0].direction == Vec3{0.0f, -1.0f, 0.0f}));
            CHECK(near(*rows[0].cone, 60.0f));
            CHECK(near(*rows[0].inner, 30.0f));
            CHECK((*rows[0].srgb == Vec3{1.0f, 0.5f, 0.0f}));
            CHECK(near(*rows[0].intensity, 0.12f));
            CHECK(near(*rows[0].range, 900.0f));
            CHECK(rows[1].texture == 26626);
            CHECK(!rows[1].kind.has_value());
        }
        CHECK(LampSpots::parse(R"({})").empty());
        CHECK(LampSpots::parse(R"({"lamps": []})").empty());

        CHECK_THROWS(LampSpots::parse(R"({"tables": []})"));
        CHECK_THROWS(LampSpots::parse(R"({"lamps": [{"bogus": 1}]})"));
        CHECK_THROWS(LampSpots::parse(R"({"lamps": [{"kind": "cone"}]})"));
        CHECK_THROWS(LampSpots::parse(R"({"lamps": [{"direction": [1, 0]}]})"));
        CHECK_THROWS(
            LampSpots::parse(R"({"lamps": [{"direction": [0, 0, 0]}]})"));
        CHECK_THROWS(LampSpots::parse(R"({"lamps": [{"texture": "216"}]})"));
        CHECK_THROWS(
            LampSpots::parse(R"({"lamps": [{"texture": "216/128"}]})"));
        CHECK_THROWS(LampSpots::parse(R"({"lamps": [{"map": 1.5}]})"));
        CHECK_THROWS(LampSpots::parse(R"({"lamps": {}})"));

        // A mod's lights/lamps.json is the current set; a broken one leaves
        // none (logged).
        {
            const TempDir root;
            write_file(root.path() / "lights" / "lamps.json",
                       R"({"lamps": [{"map": 210, "kind": "omni"}]})");
            const auto mods = mount_folder(root.path());
            ModContent::mount(mods, std::nullopt, false);
            const std::vector<LampOverride>& current = LampSpots::current();
            CHECK_EQ(std::size_t(1), current.size());
            if (!current.empty()) {
                CHECK(current[0].map == 210);
                CHECK(current[0].kind == LampKind::Omni);
            }
            ModContent::unmount();
            CHECK(LampSpots::current().empty());
        }
        {
            const TempDir root;
            write_file(root.path() / "lights" / "lamps.json", "{broken");
            const auto mods = mount_folder(root.path());
            ModContent::mount(mods, std::nullopt, false);
            CHECK(LampSpots::current().empty());
            ModContent::unmount();
        }
    }

    // MastLamps: an outdoor map light standing at a tall sprite becomes the
    // sprite's floodlight - lifted to its head, straight down, brighter and
    // reaching further the taller the post; the nearest post wins.
    {
        const auto cos_deg = [](float degrees) {
            return std::cos(degrees * 3.14159265358979323846f / 180.0f);
        };
        const std::vector<MastLamps::Post> posts{
            {Vec3{100.0f, 0.0f, -200.0f}, 400.0f, (216 << 7) | 5},
            {Vec3{160.0f, 0.0f, -200.0f}, 300.0f, (216 << 7) | 6},
            {Vec3{1000.0f, 0.0f, -200.0f}, 1000.0f, (216 << 7) | 7}};

        MapLight at_foot;
        at_foot.position = Vec3{110.0f, 25.0f, -190.0f};
        at_foot.colour = Vec3{1.0f, 0.9f, 0.7f};
        at_foot.range = 500.0f;
        const std::optional<PointLight> found =
            MastLamps::heads(at_foot, posts);
        CHECK(found.has_value());
        if (found) {
            CHECK((found->position == Vec3{100.0f, 368.0f, -200.0f}));
            CHECK(near(found->range, 2400.0f));  // 400 * 6
            CHECK(found->is_spot());
            CHECK((found->spot_direction == -Vec3::unit_y()));
            CHECK(near(found->spot_cos_inner, cos_deg(30.0f)));
            CHECK(near(found->spot_cos_outer, cos_deg(62.0f)));
            CHECK(near(found->energy, energy_at_ref(12.0f)));
            CHECK((found->colour == at_foot.colour));
        }

        // The map's own range stays when it reaches further; the range clamp
        // keeps a very tall post at 3200.
        MapLight long_range = at_foot;
        long_range.range = 5000.0f;
        CHECK(near(MastLamps::heads(long_range, posts)->range, 5000.0f));
        MapLight tall = at_foot;
        tall.position = Vec3{1000.0f, 25.0f, -200.0f};
        CHECK(near(MastLamps::heads(tall, posts)->range, 3200.0f));

        // Nearest post wins: 40 across the first, 20 the second.
        MapLight between = at_foot;
        between.position = Vec3{140.0f, 25.0f, -200.0f};
        const std::optional<PointLight> nearest =
            MastLamps::heads(between, posts);
        CHECK(nearest.has_value());
        if (nearest) {
            CHECK((nearest->position == Vec3{160.0f, 276.0f, -200.0f}));
        }

        // Above the head is no post; nor is anything out of reach.
        MapLight above = at_foot;
        above.position.y = 400.0f;  // the head is at 368
        CHECK(!MastLamps::heads(above, posts).has_value());
        MapLight away = at_foot;
        away.position.x = 400.0f;
        CHECK(!MastLamps::heads(away, posts).has_value());
        CHECK(!MastLamps::heads(at_foot, {}).has_value());

        // Apply fills a matching light's heads and leaves the others alone.
        std::vector<MapLight> lights{at_foot, away};
        const PointLight kept{Vec3{1.0f, 2.0f, 3.0f}, Vec3{1.0f, 1.0f, 1.0f},
                              10.0f, 1.0f};
        lights[1].heads.push_back(kept);
        const std::vector<MapLight> applied =
            MastLamps::apply(lights, posts);
        CHECK_EQ(std::size_t(1), applied[0].heads.size());
        if (!applied[0].heads.empty()) {
            CHECK(near(applied[0].heads[0].position.y, 368.0f));
        }
        CHECK_EQ(std::size_t(1), applied[1].heads.size());

        // Outdoors only, and every post is a tall, placed sprite.
        if (const std::optional<std::string> dir = game_data_dir()) {
            if (const std::unique_ptr<GameData> data = GameData::open(*dir)) {
                if (const std::optional<MapFile> outdoor =
                        data->load_map(210)) {
                    const std::vector<MastLamps::Post> placed =
                        MastLamps::posts_of(*data, *outdoor, 210);
                    CHECK(outdoor->is_outdoor());
                    for (const MastLamps::Post& post : placed) {
                        CHECK(post.height >= MastLamps::min_height);
                        CHECK(post.sprite_index >= 0);
                    }
                    if (const std::optional<WldTerrain> wld =
                            data->load_wld(210)) {
                        for (const MastLamps::Post& post : placed) {
                            CHECK(near(
                                post.foot.y,
                                static_cast<float>(wld->height_at(
                                    post.foot.x, -post.foot.z))));
                        }
                    }
                }
                for (int number = 1; number <= 8; ++number) {
                    const std::optional<MapFile> indoor =
                        data->load_map(number);
                    if (indoor && !indoor->is_outdoor()) {
                        CHECK(MastLamps::posts_of(*data, *indoor, number)
                                  .empty());
                        break;
                    }
                }
            }
        }
    }

    // Atmosphere: the hash and the smoke sources.
    {
        CHECK((Atmosphere::hash3(0, 1) == Atmosphere::hash3(0, 1)));
        CHECK(!(Atmosphere::hash3(3, 1) == Atmosphere::hash3(3, 2)));
        for (int i = -5; i < 50; i += 7) {
            const Vec3 h = Atmosphere::hash3(i, i & 7);
            CHECK((h.x >= 0.0f && h.x < 1.0f));
            CHECK((h.y >= 0.0f && h.y < 1.0f));
            CHECK((h.z >= 0.0f && h.z < 1.0f));
        }

        LampLight fire;
        fire.position = Vec3{10.0f, 20.0f, 30.0f};
        fire.range = 900.0f;
        fire.flicker = true;
        LampLight steady;
        steady.range = 900.0f;
        steady.flicker = false;
        const std::vector<SmokeSource> sources = Atmosphere::sources_of(
            {fire, steady},
            {{27653, Vec3{1.0f, 2.0f, 3.0f}},
             {27654, Vec3{4.0f, 5.0f, 6.0f}}});
        CHECK_EQ(std::size_t(2), sources.size());
        if (sources.size() == 2) {
            CHECK((sources[0].top == Vec3{10.0f, 85.0f, 30.0f}));
            CHECK(near(sources[0].height, 100.0f));  // 900 / 9
            CHECK((sources[1].top == Vec3{1.0f, 57.0f, 3.0f}));
            CHECK(near(sources[1].height, 60.0f));
        }
        CHECK(Atmosphere::sources_of({}, {}).empty());
    }

    // FireFlames: the palette mask, the sprite looks and a flame's shape.
    {
        CHECK(FireFlames::is_fire_colour(220, 140, 60));
        CHECK(!FireFlames::is_fire_colour(150, 100, 50));
        CHECK(!FireFlames::is_fire_colour(220, 80, 120));
        CHECK(!FireFlames::is_fire_colour(220, 150, 130));
        CHECK(!FireFlames::is_fire_colour(100, 100, 90));

        std::vector<std::uint8_t> rgba(8, 255);
        rgba[0] = 220;  // a flame: cut out
        rgba[1] = 140;
        rgba[2] = 60;
        rgba[4] = 30;  // stone: kept
        rgba[5] = 30;
        rgba[6] = 30;
        const std::vector<std::uint8_t> mask = FireFlames::mask_palette(
            skynet::formats::ByteSpan{rgba.data(), rgba.size()});
        CHECK_EQ(static_cast<int>(rgba.size()),
                 static_cast<int>(mask.size()));
        CHECK_EQ(0, static_cast<int>(mask[3]));
        CHECK_EQ(255, static_cast<int>(mask[7]));
        CHECK_EQ(220, static_cast<int>(mask[0]));

        // A barrel keeps its sprite under the flame; a camp fire's and a plain
        // flame's DOS art goes.
        CHECK(!FireFlames::replaces(26626));
        CHECK(FireFlames::replaces(27904));
        CHECK(FireFlames::replaces(27653));
        CHECK(FireFlames::replaces(0x6000));
        CHECK(!FireFlames::replaces(0));
        CHECK(!FireFlames::burns(ParticleLevel::Off));
        CHECK(FireFlames::burns(ParticleLevel::Low));
        CHECK(FireFlames::burns(ParticleLevel::High));

        CHECK(FireFlames::sprite_look(27653, ParticleLevel::Off) ==
              FireSpriteLook::Dos);
        CHECK(FireFlames::sprite_look(0, ParticleLevel::High) ==
              FireSpriteLook::Dos);
        CHECK(FireFlames::sprite_look(27904, ParticleLevel::Low) ==
              FireSpriteLook::Hidden);
        CHECK(FireFlames::sprite_look(26626, ParticleLevel::Low) ==
              FireSpriteLook::Masked);

        const float shape_seed =
            static_cast<float>((5u * 2654435761u) % 997u) / 97.0f;
        const std::optional<FireFlame> flame =
            FireFlames::of(27653, Vec3{1.0f, 2.0f, 3.0f}, 100.0f, 200.0f, 5);
        CHECK(flame.has_value());
        CHECK(flame->base == Vec3(1.0f, 2.0f, 3.0f));
        CHECK(near(flame->width, 90.0f));
        CHECK(near(flame->height, 200.0f));
        CHECK(near(flame->phase, EmissiveLamps::phase_of(5)));
        CHECK(near(flame->seed, shape_seed));

        const std::optional<FireFlame> camp =
            FireFlames::of(27904, Vec3::zero(), 100.0f, 200.0f, 5);
        CHECK(near(camp->width, 72.0f));
        CHECK(near(camp->height, 160.0f));
        CHECK(camp->base == Vec3::zero());

        const std::optional<FireFlame> wreck =
            FireFlames::of(26627, Vec3::zero(), 100.0f, 200.0f, 5);
        CHECK(near(wreck->width, 90.0f));
        CHECK(near(wreck->height, 180.0f));

        const std::optional<FireFlame> barrel =
            FireFlames::of(26626, Vec3::zero(), 100.0f, 200.0f, 5);
        CHECK(barrel.has_value());
        CHECK(near(barrel->height, 140.0f));
        CHECK(near(barrel->width, 54.0f));
        CHECK(near(barrel->base.y, 100.0f));

        // A camp sprite with its own height factor (0.9).
        const std::optional<FireFlame> low_camp =
            FireFlames::of(27906, Vec3::zero(), 100.0f, 200.0f, 5);
        CHECK(near(low_camp->height, 200.0f * 0.9f * 0.8f));
        CHECK(near(low_camp->width, 100.0f * 0.9f * 0.8f));

        CHECK(!FireFlames::of(0, Vec3::zero(), 100.0f, 200.0f, 5)
                   .has_value());
    }

    // ImpactEffects: the per-level counts (the table's rows are these
    // numbers), and the rows it reads agree on the lifetimes.
    {
        CHECK_EQ(0, ImpactEffects::blast_fire[0]);
        CHECK_EQ(0, ImpactEffects::blast_ring[0]);
        CHECK_EQ(0, ImpactEffects::blast_sparks[0]);
        CHECK_EQ(0, ImpactEffects::blast_smoke[0]);
        CHECK_EQ(0, ImpactEffects::puff_dust[0]);
        CHECK_EQ(0, ImpactEffects::puff_sparks[0]);
        CHECK_EQ(0, ImpactEffects::thrown_sparks[0]);
        CHECK(ImpactEffects::blast_fire[2] >
              ImpactEffects::blast_fire[1]);
        CHECK(ImpactEffects::blast_ring[2] >
              ImpactEffects::blast_ring[1]);
        CHECK(ImpactEffects::blast_sparks[2] >
              ImpactEffects::blast_sparks[1]);
        CHECK(ImpactEffects::blast_smoke[2] >
              ImpactEffects::blast_smoke[1]);
        CHECK(ImpactEffects::puff_dust[2] >
              ImpactEffects::puff_dust[1]);
        CHECK(ImpactEffects::puff_sparks[2] >
              ImpactEffects::puff_sparks[1]);
        CHECK(near(ImpactEffects::spark_colour.x, 4.2f));
        CHECK(near(ImpactEffects::spark_colour.y, 2.1f));
        CHECK(near(ImpactEffects::spark_colour.z, 0.6f));
        CHECK(near(ImpactEffects::spark_time, 0.45f));

        const EffectTable table = EffectTable::defaults();
        const skynet::data::EffectRow& fire = table.at(EffectTable::explosion);
        const skynet::data::EffectRow& ring =
            table.at(EffectTable::explosion_dust);
        const skynet::data::EffectRow& debris =
            table.at(EffectTable::explosion_debris);
        const skynet::data::EffectRow& puffs =
            table.at(EffectTable::impact_sparks);
        const skynet::data::EffectRow& sparks = table.at(EffectTable::sparks);
        // The draws read the lifetimes from the rows.
        CHECK(near(static_cast<float>(fire.life),
                   ImpactEffects::fireball_life));
        CHECK(near(static_cast<float>(ring.life),
                   ImpactEffects::ring_life));
        CHECK(near(static_cast<float>(debris.life),
                   ImpactEffects::blast_spark_life));
        CHECK(near(static_cast<float>(puffs.life),
                   ImpactEffects::puff_spark_life));

        // The counts are the rows' (none at OFF, the high row past the low).
        CHECK_EQ(0, EffectTable::count(fire, ParticleLevel::Off));
        CHECK_EQ(ImpactEffects::blast_fire[1],
                 EffectTable::count(fire, ParticleLevel::Low));
        CHECK_EQ(ImpactEffects::blast_fire[2],
                 EffectTable::count(fire, ParticleLevel::High));
        CHECK_EQ(ImpactEffects::blast_ring[2],
                 EffectTable::count(ring, ParticleLevel::High));
        CHECK_EQ(ImpactEffects::blast_smoke[2],
                 EffectTable::count(
                     table.at(EffectTable::explosion_smoke),
                     ParticleLevel::High));
        CHECK_EQ(ImpactEffects::puff_dust[2],
                 EffectTable::count(table.at(EffectTable::impact_dust),
                                    ParticleLevel::High));
        CHECK_EQ(ImpactEffects::puff_sparks[2],
                 EffectTable::count(puffs, ParticleLevel::High));
        CHECK_EQ(ImpactEffects::thrown_sparks[0],
                 EffectTable::count(sparks, ParticleLevel::Off));
    }

    // EnhancedEffects: its light cache starts empty, and forget() leaves it
    // so (apply()/gather() need a renderer and a level).
    {
        EnhancedEffects effects;
        CHECK(effects.lights() == nullptr);
        effects.forget();
        CHECK(effects.lights() == nullptr);
    }

    // EffectPreview: a fire at 120 units, age 0; a one-off effect loops past
    // its duration, a lasting one never does; an unknown name throws.
    {
        EffectPreview preview;
        CHECK(preview.effect() == EffectTable::fire);
        CHECK(preview.age() == 0.0f);
        CHECK(near(preview.scale, EffectPreview::default_scale));

        CHECK(near(EffectPreview::duration("explosion"),
                   skynet::weapons::BlastCloud::max_life));
        CHECK(near(EffectPreview::duration(EffectTable::explosion_smoke),
                   skynet::weapons::BlastCloud::max_life));
        CHECK(near(EffectPreview::duration("impact_dust"),
                   skynet::weapons::BulletPuff::max_life));
        CHECK(near(EffectPreview::duration("Sparks"), 1.0f));
        CHECK(std::isinf(EffectPreview::duration("fire")));
        CHECK(std::isinf(EffectPreview::duration("motes")));

        preview.spawn("EXPLOSION", {1.0f, 2.0f, 3.0f});
        CHECK(preview.effect() == EffectTable::explosion);
        CHECK(preview.at().y == 2.0f);
        preview.advance(5.0f);
        CHECK(near(preview.age(),
                   5.0f - skynet::weapons::BlastCloud::max_life));
        preview.advance(-3.0f);
        CHECK(near(preview.age(),
                   5.0f - skynet::weapons::BlastCloud::max_life));

        preview.spawn("fire", {});
        preview.advance(100.0f);
        CHECK(near(preview.age(), 100.0f));

        CHECK_THROWS(preview.spawn("nonsense", {}));
    }
}

TEST_CASE("enhanced: new map at the old address gets its lights") {
    // MAP.010 is freed and MAP.011 is loaded at its address (the owner's log:
    // no "Lights on MAP.11", the corridor dark): the lights built for MAP.010
    // must not serve MAP.011.
    int place = 0;
    const auto* at = reinterpret_cast<const Level*>(&place);
    const EnhancedEffects::LevelKey map_010{at, 1};
    const EnhancedEffects::LevelKey map_011{at, 2};

    CHECK(EnhancedEffects::same_level(map_010, map_010));
    CHECK_FALSE(EnhancedEffects::same_level(map_010, map_011));
}

}  // TEST_SUITE

}  // namespace skynet_tests
