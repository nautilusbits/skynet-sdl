// Package G5: the C# 1.2-HEAD campaign (Campaign/HitFlashTests,
// RadiationTests, MissionGrantTests, SaveGameTests, CampaignTests,
// PickupReachTests, Audio/ShockSoundsTests, Enemies/RobotAiSaveTests,
// DevTools/SessionCommandsTests). Data tests run when SKYNET_TEST_DATA names
// SkyNET's folder; Future Shock's when it sits beside it.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <cstdlib>
#include <iterator>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "retroeng/audio/mixer.h"
#include "retroeng/core/command_registry.h"
#include "retroeng/core/loop.h"
#include "retroeng/physics/collision_world.h"
#include "data/game_tables.h"
#include "formats/ais_data.h"
#include "formats/game_data.h"
#include "formats/palette.h"
#include "audio/player_sounds.h"
#include "audio/sound_bank.h"
#include "audio/sound_event.h"
#include "gameplay/campaign/campaign_controls.h"
#include "gameplay/campaign/destruction_table.h"
#include "gameplay/campaign/game_session.h"
#include "gameplay/campaign/hit_flash.h"
#include "gameplay/campaign/mission_grants.h"
#include "gameplay/campaign/pilot.h"
#include "gameplay/campaign/radiation.h"
#include "gameplay/campaign/save_game.h"
#include "gameplay/campaign/win_movie_slot.h"
#include "gameplay/campaign/session_commands.h"
#include "gameplay/campaign/soldier_hazards.h"
#include "net/dm_protocol.h"
#include "gameplay/enemies/enemy.h"
#include "gameplay/enemies/robot_colliders.h"
#include "gameplay/enemies/robots.h"
#include "gameplay/player/player_controller.h"
#include "gameplay/vehicles/vehicle_rig.h"
#include "gameplay/weapons/weapon_system.h"
#include "support/test_support.h"

namespace skynet_tests {

namespace {

using skynet::formats::GameData;
using skynet::missions::MissionTable;
using skynet::missions::PlayerMode;
using skynet::formats::GameDataLocator;
using skynet::formats::GameKind;
using namespace skynet::campaign;

// DOS's flash step: 40 rows a second.
constexpr float row_seconds = 1.0f / 40.0f;
constexpr int bullets = 0;
constexpr int satchels = 9;

std::string env_dir() {
    const char* value = std::getenv("SKYNET_TEST_DATA");
    return value != nullptr ? value : std::string();
}

std::unique_ptr<GameData> sky_net_data() {
    const std::string dir = env_dir();
    return dir.empty() ? nullptr : GameData::open(dir);
}

/// Future Shock's data beside SKYNET_TEST_DATA's SkyNET folder; null: none.
std::unique_ptr<GameData> shock_data() {
    const std::string dir = env_dir();
    if (dir.empty()) {
        return nullptr;
    }
    const std::optional<std::string> other = GameDataLocator::other_game_dir(dir);
    return other ? GameData::open(*other, dir) : nullptr;
}

void tick(GameSession& session, float seconds) {
    const CampaignControls controls = CampaignControls::create();
    for (float t = 0.0f; t < seconds; t += GameSession::dt) {
        controls.tick(session, retroeng::TickInput{});
    }
}

void win(GameSession& session) {
    CHECK(session.complete_mission());
    tick(session, MissionEnd::complete_delay + MissionEnd::complete_hold + 0.5f);
}

std::vector<int> rows(HitFlash& flash) {
    std::vector<int> out;
    while (const std::optional<int> row = flash.row()) {
        out.push_back(*row);
        flash.tick(row_seconds);
    }
    return out;
}

// ------------------------------------------------------------- no data

void hit_flash_rows() {
    HitFlash flash;
    CHECK(!flash.row().has_value());
    flash.start();
    CHECK(rows(flash) == (std::vector<int>{0, 1, 2, 3, 4, 5, 6, 7}));
    CHECK(!flash.active());

    // Later flashes start at row 4.
    flash.start();
    CHECK(rows(flash) == (std::vector<int>{4, 5, 6, 7}));

    // A map entry starts from row 0 again.
    flash.start();
    flash.reset();
    CHECK(!flash.row().has_value());
    flash.start();
    CHECK_EQ(0, *flash.row());
}

void hit_flash_times() {
    HitFlash flash;
    CHECK_EQ(0.0f, flash.strength());
    flash.start();
    CHECK_EQ(1.0f, flash.strength());
    flash.tick(0.17f);
    CHECK(flash.active());
    flash.tick(0.01f);
    CHECK(!flash.active());

    // 4.0 -> past 7.0 at 40 rows a second: 75 ms.
    flash.start();
    flash.tick(0.07f);
    CHECK(flash.active());
    flash.tick(0.01f);
    CHECK(!flash.active());
}

void radiation_points() {
    CHECK_EQ(0.0f, Radiation::points(0, 1.0f));
    // At least a point a frame.
    CHECK_EQ(1.0f, Radiation::points(10, 1.0f / 35.0f));
    CHECK_EQ(50.0f, Radiation::points(50, 1.0f));
}

void drowning_hit_shows_no_flash() {
    // DOS 0x12eb86 clears the red-flash bit after each drowning hit; the
    // radiation's silent hit keeps it.
    retroeng::physics::CollisionWorld world;
    skynet::player::PlayerController player(world);
    Soldier soldier(player);
    int flashes = 0;
    soldier.survived = [&flashes] { ++flashes; };
    soldier.drown(10.0f);
    CHECK(soldier.health < Soldier::max_health);
    CHECK_EQ(0, flashes);
    soldier.hurt(10.0f, true);
    CHECK_EQ(1, flashes);
}

void heartbeat_below_a_fifth() {
    // DOS 0x122de1: lost x 1024 / 1000 from 0x338 (824) heart1, from 0x39c
    // (924) heart2.
    CHECK_EQ(-1, SoldierHazards::heartbeat_sound(Soldier::max_health, Soldier::max_health));
    CHECK_EQ(-1, SoldierHazards::heartbeat_sound(196.0f, Soldier::max_health));
    CHECK_EQ(SoldierHazards::heart_slow, SoldierHazards::heartbeat_sound(195.0f, Soldier::max_health));
    CHECK_EQ(SoldierHazards::heart_slow, SoldierHazards::heartbeat_sound(98.0f, Soldier::max_health));
    CHECK_EQ(SoldierHazards::heart_fast, SoldierHazards::heartbeat_sound(97.0f, Soldier::max_health));
    CHECK_EQ(SoldierHazards::heart_fast, SoldierHazards::heartbeat_sound(1.0f, Soldier::max_health));

    // A deathmatch's full bar is 150: silent there, the same shares below.
    const float dm = skynet::net::DmProtocol::dos_health;
    CHECK_EQ(-1, SoldierHazards::heartbeat_sound(dm, dm));
    CHECK_EQ(-1, SoldierHazards::heartbeat_sound(30.0f, dm));
    CHECK_EQ(SoldierHazards::heart_slow, SoldierHazards::heartbeat_sound(29.0f, dm));
    CHECK_EQ(SoldierHazards::heart_fast, SoldierHazards::heartbeat_sound(14.0f, dm));
}

void blast_measures_to_the_eye() {
    // 0x124a40: the soldier's blast distance is from his eye (0x1049b4).
    retroeng::physics::CollisionWorld world;
    skynet::player::PlayerController player(world);
    player.spawn(retroeng::Vec3{10.0f, 0.0f, 20.0f}, 0.0f);
    Soldier soldier(player);
    const retroeng::Vec3 eye = player.eye_position();
    CHECK(retroeng::distance(eye, soldier.blast_origin()) < 1e-4f);
}

void blast_shoves_the_soldier() {
    // 0x124b0c: a blast that hurts him adds unit(eye - blast) x points >> 9
    // to his speed (8.8): half the points in u/s.
    retroeng::physics::CollisionWorld world;
    skynet::player::PlayerController player(world);
    player.spawn(retroeng::Vec3{}, 0.0f);
    Soldier soldier(player);
    soldier.take_damage(skynet::Damage{100.0f, skynet::DamageKind::Blast,
                                       retroeng::Vec3{0.0f, 0.0f, 0.0f},
                                       false});
    CHECK(std::abs(player.velocity.y - 50.0f) < 1e-3f);
    CHECK(std::abs(player.velocity.x) < 1e-3f);
}

/// A robot's body the shots pass through.
class RobotStub : public skynet::Damageable {
public:
    retroeng::Vec3 centre() const override { return {0.0f, 0.0f, -2000.0f}; }
    float radius() const override { return 30.0f; }
    bool alive() const override { return true; }
    void take_damage(const skynet::Damage&) override {}
};

void crouch_shrinks_the_shot_body() {
    // 0x12bffa: a crouching soldier's shot body sinks with his eye (the
    // spheres at eye - 20 and half that); a shot at 60 over his feet then
    // passes over him.
    for (const bool crouched : {false, true}) {
        retroeng::physics::CollisionWorld world;
        skynet::player::PlayerController player(world);
        player.spawn(retroeng::Vec3{}, 0.0f);
        player.eye = crouched ? skynet::player::PlayerController::crouch_eye
                              : skynet::player::PlayerController::eye_height;
        Soldier soldier(player);
        skynet::weapons::WeaponSystem weapons(
            skynet::weapons::WeaponTable::shipped(), world);
        weapons.player = &soldier;
        weapons.damage_to_player = 1.0f;
        RobotStub robot;
        weapons.enemy_fire(robot, weapons.table().ammo[1],
                           retroeng::Vec3{0.0f, 60.0f, -500.0f},
                           retroeng::Vec3{0.0f, 0.0f, 1.0f}, 1000.0f);
        for (int i = 0; i < 60; ++i) {
            weapons.tick(skynet::weapons::WeaponInput{},
                         skynet::weapons::Shooter{player.eye_position(), 0.0f,
                                                  0.0f, retroeng::Vec3{}},
                         GameSession::dt);
        }
        CHECK((soldier.health < Soldier::max_health) == !crouched);
    }
}

void mission_grants_table() {
    // SkyNET: mission 3 (row 2) restocks 200 bullets; row 0 none.
    CHECK(MissionGrants::of(GameKind::SkyNet, 0).empty());
    CHECK_EQ(200, MissionGrants::of(GameKind::SkyNet, 2)[0].amount);
    // Future Shock's row 10 (MAP.130) brings two satchels (#67).
    const std::vector<AmmoGrant>& row10 =
        MissionGrants::of(GameKind::FutureShock, 10);
    CHECK_EQ(satchels, row10.back().pool);
    CHECK_EQ(2, row10.back().amount);
    CHECK(MissionGrants::of(GameKind::FutureShock, 99).empty());
}

void win_movie_slot() {
    WinMovieSlot slot;
    slot.won(std::string("SEQ30A"));
    CHECK(slot.take(MissionStart::Next) == std::optional<std::string>("SEQ30A"));
    CHECK(!slot.take(MissionStart::Next).has_value());
    slot.won(std::string("SEQ30A"));
    CHECK(!slot.take(MissionStart::Restart).has_value());
    slot.won(std::string("SEQ30A"));
    slot.drop();
    CHECK(!slot.take(MissionStart::Next).has_value());
    CHECK(*MissionTable::sky_net().by_number(3)->win_movie == "SEQ30A");
}

void destruction_spreads() {
    const DestructionTable table = DestructionTable::load();
    CHECK(!table.listed(0));
    CHECK(table.listed(1));
    CHECK_EQ(0, table.spread_of(-1));
    CHECK_EQ(table.spreads().size(), table.blasts().size());
}

SaveGame sample() {
    SaveGame s;
    s.game = GameKind::SkyNet;
    s.mission = 1;
    s.map = 214;
    s.previous_map = 210;
    s.health = 880.0f;
    SavedMap map;
    map.map = 214;
    map.taken = {0x1000};
    map.dead = {0x2000};
    s.maps.push_back(map);
    skynet::enemies::RobotSnapshot robot;
    robot.marker_offset = 0x2000;
    robot.hp = 150.0f;
    s.robots.push_back(robot);
    s.saved = unix_epoch_ticks;
    // Format 3 on writes the statistics: an empty sheet reads back as one.
    s.stats = SavedStats{};
    SavedVehicle ride;
    ride.mode = PlayerMode::Jeep;
    ride.hull = 640.0f;
    ride.energy = 700;
    ride.altitude = 512.0f;
    s.ride = ride;
    return s;
}

void save_parts_round_trip() {
    SaveGame save = sample();
    save.robots[0].parts = std::vector<float>{200.0f, 0.0f, 75.0f};
    save.robots[0].gone = 0b010;
    save.robots[0].senses = std::vector<std::uint8_t>{0, 9, 2};
    save.maps[0].shot_off = {SavedShotOff{0x2000, 0b110}};
    CHECK_EQ(15, SaveFile::version);

    const SaveGame back = SaveFile::read(SaveFile::write(save));
    CHECK(back == save);
    CHECK(back.maps[0].shot_off == save.maps[0].shot_off);
    CHECK(*back.robots[0].parts == (std::vector<float>{200.0f, 0.0f, 75.0f}));
    CHECK_EQ(std::uint64_t{0b010}, back.robots[0].gone);

    // A format-9 file (the build before): every segment whole.
    const SaveGame old = SaveFile::read(SaveFile::write(save, 9));
    CHECK(old.maps[0].shot_off.empty());
    CHECK(!old.robots[0].parts.has_value());
    CHECK_EQ(std::uint64_t{0}, old.robots[0].gone);
    CHECK(!old.robots[0].senses.has_value());
    CHECK_EQ(save.robots[0].hp, old.robots[0].hp);
    CHECK(old.ride.has_value());
    CHECK_EQ(512.0f, old.ride->altitude);
}

// A tampered trail (head off the ring, a NaN clock) is refused, not
// indexed out of bounds later.
void save_trail_out_of_range() {
    SaveGame save = sample();
    skynet::enemies::SavedTrail trail;
    trail.stamps.assign(150, 1);
    trail.points.assign(150, retroeng::Vec3{});

    const auto refused = [&](int head, double clock) {
        trail.head = head;
        trail.clock = clock;
        save.trail = trail;
        try {
            SaveFile::read(SaveFile::write(save));
        } catch (const skynet::campaign::SaveFormatException&) {
            return true;
        }
        return false;
    };
    CHECK(refused(-2, 1.0));
    CHECK(refused(150, 1.0));
    CHECK(refused(0, std::nan("")));
    CHECK(refused(0, 1e300));
    CHECK(!refused(149, 1.0));
}

void save_trail_round_trip() {
    SaveGame save = sample();
    skynet::enemies::SavedTrail trail;
    trail.clock = 12.5;
    trail.head = 7;
    for (int i = 0; i < 150; ++i) {
        trail.stamps.push_back(i);
        trail.points.push_back(retroeng::Vec3{static_cast<float>(i), 2.0f, 3.0f});
    }
    save.trail = trail;
    save.robots[0].node = 7;
    save.robots[0].node_stamp = 6;

    const SaveGame back = SaveFile::read(SaveFile::write(save));
    CHECK(back.trail == save.trail);
    CHECK_EQ(7, back.robots[0].node);
    CHECK_EQ(6, back.robots[0].node_stamp);

    // A format-10 file: no trail, no hover on one.
    const SaveGame old = SaveFile::read(SaveFile::write(save, 10));
    CHECK(!old.trail.has_value());
    CHECK_EQ(0, old.robots[0].node);
    CHECK_EQ(0, old.robots[0].node_stamp);
}

void save_memory_round_trip() {
    using skynet::enemies::RobotMemory;
    SaveGame save = sample();
    RobotMemory memory;
    memory.last_seen = retroeng::Vec3{1.0f, 2.0f, 3.0f};
    memory.memory_t = 12.5f;
    memory.searching = true;
    memory.search_spot = retroeng::Vec3{4.0f, 5.0f, 6.0f};
    memory.search_t = 3.25f;
    memory.wander_target = retroeng::Vec3{7.0f, 8.0f, 9.0f};
    memory.wander_t = 1.5f;
    memory.back_off_t = 0.75f;
    memory.back_off_yaw = -2.0f;
    memory.rng = 0x0123456789ABCDEFull;
    save.robots[0].memory = memory;
    CHECK(SaveFile::read(SaveFile::write(save)).robots[0].memory == memory);

    // Nothing seen yet: the sighting stays none.
    memory.last_seen.reset();
    save.robots[0].memory = memory;
    CHECK(SaveFile::read(SaveFile::write(save)).robots[0].memory == memory);

    // A format-11 file (the previous build's): no memory kept.
    CHECK(!SaveFile::read(SaveFile::write(save, 11)).robots[0].memory);
}

void save_alert_round_trip() {
    using skynet::enemies::RobotAlert;
    using skynet::enemies::RobotMemory;
    SaveGame save = sample();
    RobotMemory memory;
    memory.rng = 7;
    memory.alert = RobotAlert::Search;
    memory.alert_t = 4.5f;
    memory.post = retroeng::Vec3{10.0f, 0.0f, -20.0f};
    memory.spot = retroeng::Vec3{1.0f, 2.0f, 3.0f};
    save.robots[0].memory = memory;
    CHECK(SaveFile::read(SaveFile::write(save)).robots[0].memory == memory);

    // A format-12 file (the previous build's): idle, placed where it stands.
    const RobotMemory old = *SaveFile::read(SaveFile::write(save, 12)).robots[0].memory;
    CHECK(old.alert == RobotAlert::Idle);
    CHECK_EQ(0.0f, old.alert_t);
    CHECK(!old.post.has_value());
    CHECK(old.spot == retroeng::Vec3{});
    CHECK_EQ(std::uint64_t{7}, old.rng);

    // A format-12 robot that had seen him: fighting.
    memory.last_seen = retroeng::Vec3{5.0f, 0.0f, 5.0f};
    save.robots[0].memory = memory;
    CHECK(SaveFile::read(SaveFile::write(save, 12)).robots[0].memory->alert ==
          RobotAlert::Combat);
}

/// RobotCombatTests' sample fight.
skynet::enemies::RobotCombat sample_fight() {
    skynet::enemies::RobotCombat c;
    c.contact = true;
    c.lost_t = 0.25f;
    c.react_t = 0.4f;
    c.aim_err = 0.12f;
    c.aim_dir = retroeng::Vec3{0.0f, 0.0f, -1.0f};
    c.last_feet = retroeng::Vec3{5.0f, 0.0f, 6.0f};
    c.target_vel = retroeng::Vec3{100.0f, 0.0f, 0.0f};
    c.token = true;
    c.token_t = 1.5f;
    c.token_shots = 3;
    c.token_rest = 0.5f;
    c.cover = retroeng::Vec3{300.0f, 0.0f, -50.0f};
    c.cover_t = 2.0f;
    c.cover_held = true;
    c.cover_rest = 4.0f;
    c.cover_try = 5;
    c.strafe = -1;
    c.strafe_t = 0.75f;
    c.flank = retroeng::Vec3{-200.0f, 0.0f, 400.0f};
    c.flank_side = -1;
    c.stale_t = 0.25f;
    return c;
}

void save_fight_round_trip() {
    using skynet::enemies::RobotAlert;
    using skynet::enemies::RobotMemory;
    SaveGame save = sample();
    RobotMemory memory;
    memory.rng = 7;
    memory.alert = RobotAlert::Combat;
    memory.combat = sample_fight();
    save.robots[0].memory = memory;
    CHECK(SaveFile::read(SaveFile::write(save)).robots[0].memory == memory);

    memory.combat->cover.reset();
    save.robots[0].memory = memory;
    CHECK(SaveFile::read(SaveFile::write(save)).robots[0].memory == memory);

    // A format-13 file (the previous build's): no fight kept, the alert
    // still there.
    const RobotMemory old = *SaveFile::read(SaveFile::write(save, 13)).robots[0].memory;
    CHECK(!old.combat.has_value());
    CHECK(old.alert == RobotAlert::Combat);
}

/// RobotWitnessTests' sample search.
skynet::enemies::RobotSearch sample_leads() {
    skynet::enemies::RobotSearch s;
    s.seen_at = retroeng::Vec3{5.0f, 0.0f, 6.0f};
    s.seen_vel = retroeng::Vec3{250.0f, 0.0f, 0.0f};
    s.way = retroeng::Vec3{1.0f, 0.0f, 0.0f};
    s.lead = 2;
    s.slot = 1;
    s.lead_t = 3.5f;
    return s;
}

void save_search_round_trip() {
    using skynet::enemies::RobotAlert;
    using skynet::enemies::RobotMemory;
    SaveGame save = sample();
    RobotMemory memory;
    memory.rng = 7;
    memory.alert = RobotAlert::Search;
    memory.combat = sample_fight();
    memory.search = sample_leads();
    save.robots[0].memory = memory;
    CHECK(SaveFile::read(SaveFile::write(save)).robots[0].memory == memory);

    // A format-14 file (the previous build's): no search kept, the fight
    // still there.
    const RobotMemory old = *SaveFile::read(SaveFile::write(save, 14)).robots[0].memory;
    CHECK(!old.search.has_value());
    CHECK(old.combat == sample_fight());

    // A search timer beyond an hour loads clamped.
    memory.search->lead_t = 1e6f;
    save.robots[0].memory = memory;
    CHECK_EQ(3600.0f,
             SaveFile::read(SaveFile::write(save)).robots[0].memory->search->lead_t);
}

/// Which robot field a crafted save spoils.
enum class BadField {
    AlertT,
    Post,
    MemoryT,
    Position,
    Yaw,
    HugePosition,
    AimError,
    Cover,
    SearchWay,
};

/// A crafted save with a NaN, infinite or huge number in a robot's fields is
/// refused (a NaN alert timer held a robot suspicious for ever).
void save_bad_robot_field(BadField field) {
    using skynet::enemies::RobotAlert;
    using skynet::enemies::RobotMemory;
    SaveGame save = sample();
    skynet::enemies::RobotSnapshot& robot = save.robots[0];
    RobotMemory memory;
    memory.memory_t = 1.0f;
    memory.rng = 7;
    memory.alert = RobotAlert::Suspicious;
    memory.alert_t = 1.0f;
    const float inf = std::numeric_limits<float>::infinity();
    switch (field) {
    case BadField::AlertT:
        memory.alert_t = std::nanf("");
        break;
    case BadField::Post:
        memory.post = retroeng::Vec3{inf, 0.0f, 0.0f};
        break;
    case BadField::MemoryT:
        memory.memory_t = std::nanf("");
        break;
    case BadField::Position:
        robot.position = retroeng::Vec3{0.0f, std::nanf(""), 0.0f};
        break;
    case BadField::Yaw:
        robot.yaw = -inf;
        break;
    case BadField::HugePosition:
        robot.position = retroeng::Vec3{3e38f, 0.0f, 0.0f};
        break;
    case BadField::AimError:
        memory.combat = sample_fight();
        memory.combat->aim_err = std::nanf("");
        break;
    case BadField::Cover:
        memory.combat = sample_fight();
        memory.combat->cover = retroeng::Vec3{0.0f, inf, 0.0f};
        break;
    case BadField::SearchWay:
        memory.search = sample_leads();
        memory.search->way = retroeng::Vec3{std::nanf(""), 0.0f, 0.0f};
        break;
    }
    robot.memory = memory;
    CHECK_THROWS(SaveFile::read(SaveFile::write(save)));
}

/// Timers beyond an hour or below zero load clamped.
void save_timers_clamped() {
    using skynet::enemies::RobotMemory;
    SaveGame save = sample();
    RobotMemory memory;
    memory.memory_t = 1e6f;
    memory.search_t = -5.0f;
    memory.rng = 7;
    memory.alert_t = 1e6f;
    save.robots[0].memory = memory;
    const RobotMemory back = *SaveFile::read(SaveFile::write(save)).robots[0].memory;
    CHECK_EQ(3600.0f, back.memory_t);
    CHECK_EQ(0.0f, back.search_t);
    CHECK_EQ(3600.0f, back.alert_t);
}

void future_shock_labels_count_missions() {
    // Future Shock skips 4 and 8: MAP.070's mission is the 6th (#39).
    const struct {
        int mission;
        int map;
        const char* label;
    } cases[] = {{5, 70, "MISSION 4 MAP 070"},
                 {7, 70, "MISSION 6 MAP 070"},
                 {9, 90, "MISSION 7 MAP 090"}};
    for (const auto& c : cases) {
        SaveGame save = sample();
        save.game = GameKind::FutureShock;
        save.mission = c.mission;
        save.map = c.map;
        CHECK_EQ(0u, save.label().rfind(c.label, 0));
    }
}

void issue23_saves_read() {
    // #23's format-9 saves (Future Shock) still read.
    for (const char* name : {"issue23-map051.sav", "issue23-map035.sav"}) {
        const std::vector<std::uint8_t> bytes =
            read_file(std::string(SKYNET_TEST_SOURCE) + "/saves/" + name);
        CHECK(!bytes.empty());
        if (bytes.empty()) {
            continue;
        }
        const SaveGame save = SaveFile::read(bytes);
        CHECK(save.game == GameKind::FutureShock);
        CHECK(!save.robots.empty());
        CHECK(!save.trail.has_value());
    }
}

void controls_keys_and_triggers() {
    const CampaignControls controls = CampaignControls::create();
    CHECK_EQ(std::size_t{7}, controls.weapon_keys.size());
    for (const std::string& name : controls.names()) {
        CHECK((name != "Weapon 8" && name != "Weapon 9"));
    }

    // A number key picks its group; ITEM cycles the thrown item (#32).
    retroeng::TickInput tick;
    tick.pressed = retroeng::TickInput::bit(controls.weapon_keys[3]) |
                   retroeng::TickInput::bit(controls.next_thrown);
    const skynet::weapons::WeaponInput input = controls.weapon_input(tick);
    CHECK_EQ(3, input.group);
    CHECK_EQ(-1, input.select);
    CHECK(input.cycle_thrown);

    // The click that closed a menu does not shoot (#30).
    retroeng::TickInput held;
    held.down = retroeng::TickInput::bit(controls.fire) |
                retroeng::TickInput::bit(controls.forward);
    held.pressed = retroeng::TickInput::bit(controls.fire);
    CHECK(controls.triggers_held(held));
    const retroeng::TickInput clean = controls.without_triggers(held);
    CHECK(!controls.triggers_held(clean));
    CHECK(!clean.was_pressed(controls.fire));
    CHECK(clean.is_down(controls.forward));
}

// ------------------------------------------------------------ SkyNET data

struct Recorder : SessionListener {
    std::vector<std::string> seen;
    void status(const std::string& text) override { seen.push_back(text); }
};

struct RigListener : SessionListener {
    explicit RigListener(skynet::vehicles::VehicleRig& rig) : rig(&rig) {}
    void map_entered(GameSession&) override { rig->map_entered(); }
    skynet::vehicles::VehicleRig* rig;
};

/// The objective handler (v1.01 0x137fd0) types and sounds a text only
/// past 2 characters (0x12fa3d); an objective with none plays nothing, 0x51
/// neither.
void objective_without_text_is_silent(GameData& data) {
    constexpr int start_map = 210;
    int empty = -1;
    for (int i = 0; i < 5 && empty < 0; ++i) {
        skynet::behaviour::MissionProgress probe =
            skynet::behaviour::MissionProgress::load(data, start_map);
        if (probe.left() > 0 && probe.take(i).size() <= 2) {
            empty = i;
        }
    }
    REQUIRE(empty >= 0);

    retroeng::audio::Mixer mixer;
    skynet::audio::SoundBank sounds(mixer, [](std::string_view) {
        return std::optional<std::vector<std::uint8_t>>(
            std::vector<std::uint8_t>(64));
    });
    std::vector<skynet::audio::SoundEvent> trace;
    sounds.trace = [&trace](const skynet::audio::SoundEvent& e) {
        trace.push_back(e);
    };
    GameSession session(data, &sounds);
    session.start_at(start_map);
    REQUIRE(session.behaviour() != nullptr);
    trace.clear();
    session.behaviour()->robot_act(0x26 + empty, -1);
    for (const skynet::audio::SoundEvent& e : trace) {
        CHECK(e.id != BehaviourBridge::objective_sound);
    }
}

void session_tests(GameData& data) {
    // A new game starts in full armour; a survived hit flashes, a kill not.
    {
        GameSession session(data);
        session.start_mission(*session.table().by_number(1));
        CHECK_EQ(Soldier::max_health, session.soldier().health);
        CHECK_EQ(1.0f, session.soldier().armour);
        CHECK(!session.hit_flash().active());
        session.soldier().hurt(10.0f, true);
        CHECK(session.hit_flash().active());
        tick(session, 0.2f);
        CHECK(!session.hit_flash().active());
        session.soldier().hurt(5000.0f);
        CHECK(!session.soldier().alive());
        CHECK(!session.hit_flash().active());
    }

    // SHADE.003: eight rows of 256.
    const std::optional<std::vector<std::uint8_t>> table = HitFlash::load_table(data);
    CHECK(table.has_value());
    if (table) {
        CHECK_EQ(static_cast<std::size_t>(HitFlash::rows * skynet::formats::Palette::colors),
                 table->size());
    }

    // The next mission keeps health and armour, +1/2 and +0.5.
    {
        GameSession session(data);
        session.start_mission(*session.table().by_number(1));
        session.soldier().health = 300.0f;
        session.soldier().armour = 0.25f;
        win(session);
        CHECK_EQ(2, session.mission()->number);
        CHECK_EQ(300.0f + Soldier::max_health / 2.0f, session.soldier().health);
        CHECK(std::abs(session.soldier().armour - 0.75f) < 1e-4f);
    }

    // A vehicle mission carries no bonus.
    {
        GameSession session(data);
        skynet::vehicles::VehicleRig rig(session);
        RigListener listener(rig);
        session.set_listener(&listener);
        session.start_mission(*session.table().by_number(2));
        CHECK(rig.riding());
        session.soldier().health = 300.0f;
        session.soldier().armour = 0.25f;
        win(session);
        CHECK_EQ(3, session.mission()->number);
        CHECK_EQ(300.0f, session.soldier().health);
        CHECK(std::abs(session.soldier().armour - 0.25f) < 1e-4f);
        session.set_listener(nullptr);
    }

    // After a win, mission 3's 200 bullets; a restart grants nothing.
    {
        GameSession session(data);
        session.start_mission(*session.table().by_number(2));
        const int before = session.weapons().inventory().pool(bullets);
        win(session);
        CHECK_EQ(3, session.mission()->number);
        CHECK(session.weapons().inventory().pool(bullets) >= before);
        const int now = session.weapons().inventory().pool(bullets);
        session.restart_mission();
        CHECK_EQ(now, session.weapons().inventory().pool(bullets));
    }

    // An item beside the feet is taken; one under a roof (eye 175 over it) not.
    {
        GameSession session(data);
        session.start_mission(*session.table().by_number(1));
        const auto left = session.pickups_left();
        CHECK(!left.empty());
        if (!left.empty()) {
            const int offset = left.front().first;
            const retroeng::Vec3 at = left.front().second;
            session.player().spawn(at + retroeng::Vec3{0.0f, 100.0f, 0.0f}, 0.0f);
            tick(session, GameSession::dt / 2.0f);
            CHECK(session.taken_pickups().count(offset) == 0);
            session.player().spawn(at + retroeng::Vec3{40.0f, 0.0f, 0.0f}, 0.0f);
            tick(session, GameSession::dt / 2.0f);
            CHECK(session.taken_pickups().count(offset) == 1);
        }
    }

    // A loose map (no mission) after a lost one: it plays, and nothing of the
    // mission is left: no timer, no way back, not its restart kit.
    {
        GameSession session(data);
        session.auto_restart = false;
        session.start_mission(*session.table().by_number(1));
        tick(session, 1.0f);
        const int begun = session.capture().start_kit.pools[bullets];
        session.weapons().inventory().add_ammo(bullets, 50);
        const int carried = session.weapons().inventory().pool(bullets);
        CHECK(carried != begun);
        session.soldier().hurt(5000.0f);
        tick(session, GameSession::dt * 2.0f);
        CHECK(session.phase() == SessionPhase::Failed);
        session.start_at(605);
        CHECK_EQ(605, session.map_number());
        CHECK(session.phase() == SessionPhase::Playing);
        CHECK(session.soldier().alive());
        CHECK_EQ(0, session.previous_map());
        tick(session, MissionEnd::failed_hold + 1.0f);
        CHECK(session.phase() == SessionPhase::Playing);
        CHECK_EQ(605, session.map_number());
        CHECK_EQ(carried, session.capture().start_kit.pools[bullets]);
    }

    // A deathmatch keeps no way back to the game before it.
    {
        GameSession session(data);
        session.start_mission(*session.table().by_number(1));
        CHECK(session.start_deathmatch(605));
        CHECK_EQ(0, session.previous_map());
    }

    // MAP.235's radiation source hurts and flashes.
    {
        GameSession session(data);
        session.start_at(235);
        session.soldier().armour = 0.0f;
        const skynet::formats::MapEntity* source = nullptr;
        for (const skynet::formats::MapEntity& e : session.map_file()->entities()) {
            if (e.variant() == skynet::formats::MapEntityVariant::Sprite &&
                e.is_marker() && e.marker_type == Radiation::source_marker &&
                e.param16 > 0) {
                source = &e;
                break;
            }
        }
        CHECK(source != nullptr);
        if (source != nullptr) {
            const retroeng::Vec3 at{static_cast<float>(source->x),
                                    -static_cast<float>(source->y),
                                    -static_cast<float>(source->z)};
            const CampaignControls controls = CampaignControls::create();
            for (float t = 0.0f; t < 1.0f; t += GameSession::dt) {
                session.player().position =
                    at - retroeng::Vec3{0.0f, session.player().eye / 2.0f, 0.0f};
                session.player().velocity = retroeng::Vec3::zero();
                controls.tick(session, retroeng::TickInput{});
            }
            CHECK(session.soldier().health < Soldier::max_health - 30.0f);
            CHECK(session.hit_flash().active());
        }
    }

    // The console's hurt: a hit through the armour and the red flash.
    {
        GameSession session(data);
        session.start_mission(*session.table().by_number(1));
        retroeng::commands::CommandRegistry registry;
        skynet::campaign::SessionCommands::register_commands(
            registry, [&session]() -> GameSession& { return session; });
        CHECK(registry.run("health 500") ==
              (std::vector<std::string>{"health 500 / 1000, armour 100 %"}));
        CHECK(registry.run("surgery") ==
              (std::vector<std::string>{"health 1000 / 1000, armour 100 %"}));
        registry.run("armor 0");
        CHECK(registry.run("hurt 100") ==
              (std::vector<std::string>{"health 900 / 1000, armour 0 %"}));
        CHECK(session.hit_flash().active());
    }

    // whoami before any NEW GAME dialog (--map, --mission): the default
    // pilot's name, as DOS's start-up pair, never an empty one.
    {
        GameSession session(data);
        retroeng::commands::CommandRegistry registry;
        skynet::campaign::SessionCommands::register_commands(
            registry, [&session]() -> GameSession& { return session; });
        const std::string name =
            Pilot::defaults(session.texts().strings()).name;
        REQUIRE(!name.empty());
        CHECK(registry.run("whoami") ==
              (std::vector<std::string>{"You are " + name + "."}));
    }

    // A save from a started mission reads back equal (v11).
    {
        GameSession session(data);
        session.start_mission(*session.table().by_number(1));
        tick(session, 1.0f);
        if (session.can_save()) {
            const SaveGame saved = session.capture(unix_epoch_ticks);
            CHECK((saved.trail.has_value() || session.robots() == nullptr));
            CHECK(SaveFile::read(SaveFile::write(saved)) == saved);
        }
    }
}

// ------------------------------------------------------- robot contact

// Issue #64. SKYNET.EXE v1.01 builds every robot segment with a contact word
// of 4 in its link record (0x129b5a); the soldier's move hurts him by it
// whenever its probe meets a robot (0x12b7f1 -> 0x122d2f): 4 points a DOS
// frame, through the armour, unscaled.
constexpr float contact_points = static_cast<float>(
    skynet::enemies::RobotColliders::contact_points);

skynet::player::PlayerActions contact_keys() {
    skynet::player::PlayerActions a;
    a.forward = 0;
    a.back = 1;
    a.left = 2;
    a.right = 3;
    a.run = 4;
    a.jump = 5;
    a.crouch = 6;
    return a;
}

int type_named(const char* name) {
    for (const skynet::formats::EnemyType& t :
         skynet::data::GameTables::ais()->types()) {
        if (t.name == name) {
            return t.index;
        }
    }
    return -1;
}

retroeng::Vec3 ahead_of(const GameSession& session) {
    const float yaw = session.player().yaw;
    return {-std::sin(yaw), 0.0f, -std::cos(yaw)};
}

/// The robots holding fire, no armour, the soldier steering.
void hold_fire(GameSession& session) {
    session.robots()->set_hold_fire(true);
    session.soldier().armour = 0.0f;
}

void run_keys(GameSession& session, float seconds, std::uint64_t down) {
    retroeng::TickInput input;
    input.down = down;
    for (float t = 0.0f; t < seconds; t += GameSession::dt) {
        session.tick(input, contact_keys(), skynet::weapons::WeaponInput{},
                     false);
    }
}

std::uint64_t forward_key() {
    return retroeng::TickInput::bit(contact_keys().forward);
}

/// MAP.210, a T-800 `ahead` units in front of the soldier.
void face_robot(GameSession& session, float ahead) {
    session.start_at(210);
    hold_fire(session);
    skynet::enemies::Enemy& robot = session.robots()->add(
        type_named("t800pst"), session.player().position + ahead_of(session) * ahead);
    robot.update_transforms();
}

void robot_contact_tests(GameData& data) {
    // Walking into a robot hurts, by whole contact words.
    {
        GameSession session(data);
        face_robot(session, 60.0f);
        run_keys(session, 1.0f, forward_key());
        const float lost = Soldier::max_health - session.soldier().health;
        CHECK(lost >= contact_points * 10.0f);
        CHECK(std::fmod(lost, contact_points) == 0.0f);
    }

    // Standing clear of one does not.
    {
        GameSession session(data);
        face_robot(session, 300.0f);
        run_keys(session, 1.0f, 0);
        CHECK(session.soldier().health == Soldier::max_health);
    }
}

// Issue #93. A map object hurts by its link record's +3 word too
// (0x12b7f1 -> 0x122d2f): the spinning rotor 28502 at 0x271a on MAP.285
// carries 1, a point a DOS frame to a soldier whose move meets it.
void rotor_contact_test(GameData& data) {
    constexpr int rotor = 0x271a;
    GameSession session(data);
    session.start_at(285);
    hold_fire(session);
    const skynet::formats::MapFile* map = session.map_file();
    REQUIRE(map != nullptr);
    const skynet::formats::MapEntity* e = map->try_get_entity_at(rotor);
    REQUIRE(e != nullptr);
    REQUIRE(e->link.has_value());
    CHECK_EQ(1, e->link->unknown3);

    // On the floor under the hub, 150 south of it, walking north into it.
    // One second: at the DOS rate, a quarter turn a second (0x138544), the
    // blades let him drop down the shaft soon after; that fall is no
    // contact.
    const retroeng::Vec3 hub{static_cast<float>(e->x),
                             static_cast<float>(-e->y),
                             static_cast<float>(-e->z)};
    session.player().spawn(hub + retroeng::Vec3{0.0f, -80.0f, 150.0f}, 0.0f);
    run_keys(session, 1.0f, forward_key());
    const float lost = Soldier::max_health - session.soldier().health;
    CHECK(lost > 0.0f);
    CHECK(lost <= 35.0f);
}

/// The issue's case: a flencer hangs in front of the soldier (it stops dw6 =
/// 35 off his trail point lifted by its shape height); he steps into its arms.
void flencer_contact_test(GameData& data) {
    GameSession session(data);
    session.start_at(70);
    hold_fire(session);
    const skynet::enemies::Enemy& flencer = session.robots()->add(
        type_named("flencer"), session.player().position +
                                   ahead_of(session) * 200.0f +
                                   retroeng::Vec3{0.0f, 60.0f, 0.0f});
    run_keys(session, 0.2f, forward_key());  // a trail point (0x13b7b6)
    run_keys(session, 3.0f, 0);
    CHECK(session.soldier().health == Soldier::max_health);

    const retroeng::Vec3 to = flencer.position() - session.player().position;
    session.player().yaw = std::atan2(-to.x, -to.z);
    run_keys(session, 0.5f, forward_key());
    CHECK(session.soldier().health < Soldier::max_health);
}

// ------------------------------------------------------- Future Shock data

struct MessageLog : SessionListener {
    std::vector<std::string> seen;
    void hint(const std::string& text) override { seen.push_back(text); }
    void objective(const std::string& text) override { seen.push_back(text); }
};

// Mission 3's barrack pad (MAP.031 @14952) calls the pilot by name: its "#N"
// is the name, as SKYNET.EXE's word wrap (0x12daa8) puts it.
void shock_message_names_pilot(GameData& data) {
    GameSession session(data);
    session.start_mission(*session.table().by_number(3));
    session.start_at(31);
    session.pilot() = Pilot{"Tester", "Hawk"};
    MessageLog log;
    session.set_listener(&log);
    CHECK(session.behaviour() != nullptr);
    if (session.behaviour() == nullptr) {
        return;
    }

    session.behaviour()->walk_on(14952);
    tick(session, 0.2f);
    CHECK(!log.seen.empty());
    for (const std::string& text : log.seen) {
        CHECK(text.find('#') == std::string::npos);
    }
    bool named = false;
    for (const std::string& text : log.seen) {
        named = named || text.find("Tester") != std::string::npos;
    }
    CHECK(named);
    session.set_listener(nullptr);
}

void shock_tests(GameData& data) {
    // Future Shock's MDMDSFXS.BSA has grunt1 only: SkyNET's fill in (#22).
    retroeng::audio::Mixer mixer;
    const std::unique_ptr<skynet::audio::SoundBank> bank =
        skynet::audio::SoundBank::open(mixer, data);
    CHECK(bank != nullptr);
    if (bank) {
        for (const int id : skynet::audio::PlayerSounds::pain_grunts()) {
            CHECK(bank->get(id) != nullptr);
        }
    }

    // SKYNET.EXE reads SkyNET's SHADE.003.
    CHECK(HitFlash::load_table(data).has_value());

    // Future Shock's mission 12 win brings MAP.130's two satchels (#67).
    GameSession session(data);
    session.start_mission(*session.table().by_number(12));
    const int before = session.weapons().inventory().pool(satchels);
    win(session);
    CHECK_EQ(130, session.map_number());
    CHECK_EQ(before + 2, session.weapons().inventory().pool(satchels));

    // #23's saves load into a session.
    for (const char* name : {"issue23-map051.sav", "issue23-map035.sav"}) {
        const std::vector<std::uint8_t> bytes =
            read_file(std::string(SKYNET_TEST_SOURCE) + "/saves/" + name);
        GameSession loaded(data);
        loaded.load(SaveFile::read(bytes));
        CHECK(loaded.robots() != nullptr);
        CHECK(loaded.phase() == SessionPhase::Playing);
    }
}

/// Issue #102: Future Shock MAP.051's sewer exits to MAP.050's sets 12 and
/// 13 arrive inside the pipe SEWRENTR, on its floor, not on its roof. DOS's
/// foot init (v1.01 0x12c02f) looks for the floor from 0x50 over the feet
/// (the marker list holds marker Y + 0x10, 0x11c719); the roof stands 83
/// and 86 over them, out of that reach.
void sewer_exit_enters_the_pipe(GameData& data) {
    const std::vector<std::uint8_t> bytes = read_file(
        std::string(SKYNET_TEST_SOURCE) + "/saves/issue102-map051.sav");
    REQUIRE(!bytes.empty());
    // The marker set and the pipe roof over its marker's feet.
    const std::pair<int, float> exits[] = {{12, 386.0f}, {13, 230.0f}};
    const float roof_gap = 20.0f;

    GameSession probe(data);
    probe.load(SaveFile::read(bytes));
    REQUIRE(probe.mission_file() != nullptr);
    const std::string from = probe.instance()->id;
    int arrivals = 0;
    for (const retroeng::WorldLink& link :
         probe.mission_file()->world().links()) {
        const auto exit = std::find_if(
            std::begin(exits), std::end(exits),
            [&link](const std::pair<int, float>& e) {
                return e.first == link.arrival;
            });
        if (link.from != from || !link.to || exit == std::end(exits)) {
            continue;
        }

        GameSession session(data);
        session.load(SaveFile::read(bytes));
        REQUIRE(session.enter_instance(*link.to, link.arrival));
        CHECK_EQ(50, session.map_number());
        INFO("arrival marker set " << link.arrival);
        CHECK(session.player().position.y < exit->second - roof_gap);
        ++arrivals;
    }

    CHECK_EQ(2, arrivals);
}

}  // namespace

TEST_SUITE("session_dos") {

TEST_CASE("session_dos: sewer exit enters the pipe") {
    if (const std::unique_ptr<GameData> data = shock_data()) {
        sewer_exit_enters_the_pipe(*data);
    }
}

TEST_CASE("session_dos: hit flash rows") {
    hit_flash_rows();
}

TEST_CASE("session_dos: drowning hit shows no flash") {
    drowning_hit_shows_no_flash();
}

TEST_CASE("session_dos: heartbeat below a fifth") {
    heartbeat_below_a_fifth();
}

TEST_CASE("session_dos: blast measures to the eye") {
    blast_measures_to_the_eye();
}

TEST_CASE("session_dos: blast shoves the soldier") {
    blast_shoves_the_soldier();
}

TEST_CASE("session_dos: crouch shrinks the shot body") {
    crouch_shrinks_the_shot_body();
}

TEST_CASE("session_dos: save memory round trip") {
    save_memory_round_trip();
}

TEST_CASE("session_dos: save alert round trip") {
    save_alert_round_trip();
}

TEST_CASE("session_dos: save fight round trip") {
    save_fight_round_trip();
}

TEST_CASE("session_dos: save search round trip") {
    save_search_round_trip();
}

TEST_CASE("session_dos: more") {
    for (const BadField field :
         {BadField::AlertT, BadField::Post, BadField::MemoryT,
          BadField::Position, BadField::Yaw, BadField::HugePosition,
          BadField::AimError, BadField::Cover, BadField::SearchWay}) {
        save_bad_robot_field(field);
    }
    save_timers_clamped();
    hit_flash_times();
    radiation_points();
    mission_grants_table();
    win_movie_slot();
    destruction_spreads();
    save_parts_round_trip();
    save_trail_round_trip();
    save_trail_out_of_range();
    future_shock_labels_count_missions();
    issue23_saves_read();
    controls_keys_and_triggers();

    if (const std::unique_ptr<GameData> data = sky_net_data()) {
        session_tests(*data);
        objective_without_text_is_silent(*data);
        robot_contact_tests(*data);
        rotor_contact_test(*data);
    }
    if (const std::unique_ptr<GameData> data = shock_data()) {
        shock_tests(*data);
        shock_message_names_pilot(*data);
        flencer_contact_test(*data);
    }
}

}  // TEST_SUITE

}  // namespace skynet_tests
