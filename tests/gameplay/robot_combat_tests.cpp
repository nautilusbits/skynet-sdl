// ROBOT AI IMPROVED's combat since C# 1.8.0 (4121118): reaction delay,
// attack tokens, cover, and the ruling that robots shoot as straight as
// CLASSIC ones. Ports of RobotCombatTests and FlyingMineTests' low prop. Every
// test needs SKYNET_TEST_DATA and is skipped without it.

#include "support/test_support.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <memory>
#include <optional>
#include <set>
#include <string_view>
#include <vector>

#include "retroeng/audio/mixer.h"
#include "audio/sound_bank.h"
#include "audio/sound_event.h"
#include "gameplay/robot_fight.h"
#include "world/collision/level_collision.h"

namespace skynet_tests {

namespace {

using retroeng::Vec3;
using skynet::formats::GameData;
using skynet::Damage;
using skynet::DamageKind;
using skynet::enemies::Enemy;
using skynet::enemies::RobotAi;
using skynet::enemies::RobotCombat;
using skynet::enemies::RobotSnapshot;
using skynet::enemies::Robots;
using namespace fight;

std::unique_ptr<GameData> real_data() {
    const char* dir = std::getenv("SKYNET_TEST_DATA");
    if (dir == nullptr || *dir == '\0') {
        return nullptr;
    }
    return GameData::open(dir);
}

// ---------------------------------------------------------------- the ruling

/// The band IMPROVED's hits must land in, against CLASSIC's in the same fights:
/// not weaker (the owner's ruling, 2026-12-01). Measured: 1649 of 3250 against
/// 1197 of 2343, the same share of more shots.
constexpr float band_low = 0.9f;
constexpr float band_high = 1.5f;

int fight_hits(const GameData& data, RobotAi ai, int& shots) {
    int hits = 0;
    for (const int seed : seeds) {
        const auto r = fight::run(data, ai, seed);
        hits += r.first;
        shots += r.second;
    }
    return hits;
}

/// The ruling: IMPROVED robots are not weaker than CLASSIC ones.
void hit_band_test(const GameData& data) {
    int classic_shots = 0;
    int shots = 0;
    const auto classic = static_cast<float>(
        fight_hits(data, RobotAi::Classic, classic_shots));
    const auto hits = static_cast<float>(
        fight_hits(data, RobotAi::Improved, shots));
    std::fprintf(stderr,
                 "robot fight: classic %.0f of %d, improved %.0f of %d\n",
                 static_cast<double>(classic), classic_shots,
                 static_cast<double>(hits), shots);
    CHECK(classic > 0.0f);
    CHECK(hits >= classic * band_low);
    CHECK(hits <= classic * band_high);
}

// ---------------------------------------------------------------- aim

/// Seconds from the plasma turret's first look at him to its first shot.
float first_shot(const GameData& data, RobotAi ai) {
    const Vec3 feet{0.0f, 0.0f, -500.0f};
    Rig rig(data, world(), ai, feet);
    Enemy& turret = rig.robots->add(plasma_turret_type, Vec3{});
    std::optional<float> seen;
    for (int t = 0; t < 60 * 10; ++t) {
        rig.step();
        if (!seen && turret.sees()) {
            seen = static_cast<float>(t) * dt;
        }
        if (turret.shots_fired() > 0) {
            return static_cast<float>(t) * dt - seen.value_or(0.0f);
        }
    }
    return std::numeric_limits<float>::infinity();
}

/// The plasma turret, facing him, sees him: CLASSIC fires on its first lucky
/// roll; IMPROVED only after its reaction (0.5 s +- a quarter).
void reaction_delay_test(const GameData& data) {
    const float classic = first_shot(data, RobotAi::Classic);
    const float improved = first_shot(data, RobotAi::Improved);
    CHECK((improved >= 0.375f && improved > classic));
    CHECK(std::isfinite(improved));
}

/// A plasma turret standing on the floor: its muzzle is 6 under the origin,
/// in the floor. The bolt starts outside the model, so CLASSIC fires;
/// IMPROVED's clear-line test ran from the muzzle and never fired.
void floor_turret_test(const GameData& data, RobotAi ai) {
    const Vec3 feet{0.0f, 0.0f, -500.0f};
    Rig rig(data, world(), ai, feet);
    Enemy& turret = rig.robots->add(plasma_turret_type, Vec3{});
    for (int t = 0; t < 60 * 5 && turret.shots_fired() == 0; ++t) {
        rig.step();
    }
    CHECK(turret.shots_fired() > 0);
}

/// Robots under steady fire (ten hits a second) still shoot straight at the
/// soldier, as CLASSIC's do: a standing one is hit by nearly every bolt.
void aim_under_fire_test(const GameData& data) {
    const Vec3 feet{0.0f, 0.0f, -500.0f};
    for (const int type : {raptor_type, plasma_turret_type}) {
        Rig rig(data, world(), RobotAi::Improved, feet);
        Enemy& robot = rig.robots->add(type, Vec3{}, facing(Vec3{}, feet));
        for (int t = 0; t < 60 * 20; ++t) {
            if (t % 6 == 0) {
                robot.take_damage(
                    Damage{0.01f, DamageKind::Direct, robot.centre(), true});
            }
            rig.step();
        }

        std::fprintf(stderr, "aim under fire: type %d, %d hits of %d shots\n",
                     type, rig.soldier.hits, robot.shots_fired());
        CHECK(robot.shots_fired() >= 5);
        CHECK(rig.soldier.hits * 10 >= robot.shots_fired() * 8);
    }
}

/// A save keeps the fight: contact, token; an older save (none)
/// starts afresh.
void fight_save_test(const GameData& data) {
    const Vec3 feet{0.0f, 0.0f, -900.0f};
    Rig rig(data, world(), RobotAi::Improved, feet);
    Enemy& raptor = rig.robots->add(raptor_type, Vec3{}, facing(Vec3{}, feet));
    for (int t = 0; t < 90; ++t) {
        rig.step();
    }

    std::vector<RobotSnapshot> saved = rig.robots->snapshot();
    CHECK((saved[0].memory && saved[0].memory->combat &&
           saved[0].memory->combat->contact));
    CHECK(raptor.holds_token());

    Rig loaded(data, world(), RobotAi::Improved, feet);
    Enemy& back = loaded.robots->add(raptor_type, Vec3{}, facing(Vec3{}, feet));
    CHECK(loaded.robots->restore(saved));
    CHECK(back.holds_token());

    Rig older(data, world(), RobotAi::Improved, feet);
    Enemy& fresh = older.robots->add(raptor_type, Vec3{}, facing(Vec3{}, feet));
    saved[0].memory->combat.reset();
    CHECK(older.robots->restore(saved));
    CHECK(!fresh.holds_token());
}

/// A load mid-fight deals the tokens as the run without one (a demo from a
/// save must not desync). Raptor 0 saw him, then he went beyond the activity
/// window: in contact but stale; raptors 1 and 2 fight him there.
void load_tokens_test(const GameData& data) {
    const Vec3 near{0.0f, 0.0f, -900.0f};
    const Vec3 far{0.0f, 0.0f, -5000.0f};
    const Vec3 at[] = {{0.0f, 0.0f, 0.0f},
                       {-300.0f, 0.0f, -4200.0f},
                       {300.0f, 0.0f, -4200.0f}};
    const auto make = [&] {
        auto rig = std::make_unique<Rig>(data, world(), RobotAi::Improved, near);
        rig->robots->set_hold_fire(true);
        for (int i = 0; i < 3; ++i) {
            rig->robots->add(raptor_type, at[i], facing(at[i], i == 0 ? near : far));
        }
        return rig;
    };

    const auto rig = make();
    for (int t = 0; t < 90; ++t) {
        rig->step();
    }
    rig->soldier.feet = far;
    for (int t = 0; t < 120; ++t) {
        rig->step();
    }

    const auto& all = rig->robots->all();
    CHECK((all[1]->holds_token() || all[2]->holds_token()));
    const std::vector<RobotSnapshot> saved = rig->robots->snapshot();
    const auto trail = rig->robots->save_trail();
    const auto loaded = make();
    loaded->soldier.feet = far;
    CHECK(loaded->robots->restore(saved));
    loaded->robots->restore_trail(trail);
    bool same = true;
    for (int t = 0; t < 120; ++t) {
        rig->step();
        loaded->step();
        for (int i = 0; i < 3; ++i) {
            same = same && all[i]->holds_token() ==
                               loaded->robots->all()[i]->holds_token();
        }
    }
    CHECK(same);
}

/// A crafted save (an hour's reaction, token rest and cover, cover for a
/// T-800 that never takes any) loads held to the robot's own limits: it
/// fights on within seconds.
void crafted_fight_test(const GameData& data) {
    const Vec3 feet{0.0f, 0.0f, -600.0f};
    Rig rig(data, world(), RobotAi::Improved, feet);
    Enemy& t800 = rig.robots->add(t800_type, Vec3{}, facing(Vec3{}, feet));
    rig.step();
    RobotSnapshot s = rig.robots->snapshot()[0];
    RobotCombat hour;
    hour.contact = true;
    hour.react_t = 3600.0f;
    hour.aim_err = 0.1f;
    hour.aim_dir = Vec3{0.0f, 0.0f, -1.0f};
    hour.last_feet = feet;
    hour.target_vel = Vec3{1e6f, 0.0f, 0.0f};
    hour.token_rest = 3600.0f;
    hour.cover = Vec3{5000.0f, 0.0f, 5000.0f};
    hour.cover_t = 3600.0f;
    hour.cover_held = true;
    hour.cover_rest = 3600.0f;
    hour.strafe_t = 3600.0f;
    s.memory->combat = hour;
    CHECK(rig.robots->restore({s}));
    CHECK(!t800.in_cover());
    for (int t = 0; t < 60 * 5 && t800.shots_fired() == 0; ++t) {
        rig.step();
    }
    CHECK(t800.shots_fired() > 0);
}

// ---------------------------------------------------------------- tokens

/// Eight raptors in sight of him: at most Robots::max_attackers hold a token
/// at once, those without fire less, and the tokens go round.
void five_fire_test(const GameData& data) {
    const Vec3 feet{0.0f, 0.0f, -1000.0f};
    Rig rig(data, world(), RobotAi::Improved, feet);
    std::vector<Enemy*> raptors;
    for (int i = 0; i < 8; ++i) {
        const Vec3 at{-1050.0f + static_cast<float>(i) * 300.0f, 0.0f, 0.0f};
        raptors.push_back(&rig.robots->add(raptor_type, at, facing(at, feet)));
    }

    std::vector<int> shots(raptors.size(), 0);
    std::set<Enemy*> holders;
    int held_ticks = 0;
    int wait_ticks = 0;
    int held_shots = 0;
    int wait_shots = 0;
    bool capped = true;
    for (int t = 0; t < 60 * 30; ++t) {
        rig.step();
        int holding = 0;
        for (std::size_t i = 0; i < raptors.size(); ++i) {
            Enemy& r = *raptors[i];
            const int shot = r.shots_fired() - shots[i];
            shots[i] = r.shots_fired();
            if (r.holds_token()) {
                ++holding;
                ++held_ticks;
                held_shots += shot;
                holders.insert(&r);
            } else if (r.sees()) {
                ++wait_ticks;
                wait_shots += shot;
            }
        }
        capped = capped && holding <= Robots::max_attackers;
    }

    CHECK(capped);
    CHECK(static_cast<int>(holders.size()) > Robots::max_attackers);
    CHECK((wait_ticks > 0 && held_ticks > 0));
    CHECK(static_cast<float>(wait_shots) / static_cast<float>(wait_ticks) <
          static_cast<float>(held_shots) / static_cast<float>(held_ticks));
}

/// Ten raptors waiting for a token at once (loaded so), the farthest added
/// first: the tokens go to the nearest, not in the list's order (#91).
void near_first_test(const GameData& data) {
    constexpr int count = 10;
    const Vec3 feet{0.0f, 0.0f, -1000.0f};
    Rig rig(data, world(), RobotAi::Improved, feet);
    rig.robots->set_hold_fire(true);
    for (int i = 0; i < count; ++i) {
        // Fanned round him, 1000 units off down to 460.
        const float a = static_cast<float>(i) * 0.2f - 0.9f;
        const float r = 1000.0f - static_cast<float>(i) * 60.0f;
        const Vec3 at = feet + Vec3{std::sin(a) * r, 0.0f, std::cos(a) * r};
        rig.robots->add(raptor_type, at, facing(at, feet));
    }
    rig.step();

    // All in contact, reacted, rested, none holding.
    std::vector<RobotSnapshot> saved = rig.robots->snapshot();
    for (RobotSnapshot& s : saved) {
        REQUIRE(s.memory);
        RobotCombat c;
        c.contact = true;
        c.last_feet = feet;
        c.aim_dir = Vec3{0.0f, 0.0f, -1.0f};
        s.memory->combat = c;
    }
    REQUIRE(rig.robots->restore(saved));
    rig.step();

    const auto& all = rig.robots->all();
    for (int i = 0; i < count; ++i) {
        CHECK(all[static_cast<std::size_t>(i)]->holds_token() ==
              (i >= count - Robots::max_attackers));
    }
}

/// A drone in sight without a token keeps its attack height, where its aim
/// gate opens; high over him it never fired (#91). Five raptors nearer hold
/// the tokens first.
void tokenless_hover_test(const GameData& data) {
    const Vec3 feet{0.0f, 0.0f, -1000.0f};
    Rig rig(data, world(), RobotAi::Improved, feet);
    rig.robots->set_hold_fire(true);
    for (int i = 0; i < Robots::max_attackers; ++i) {
        const Vec3 at{-400.0f + static_cast<float>(i) * 200.0f, 0.0f, -400.0f};
        rig.robots->add(raptor_type, at, facing(at, feet));
    }
    const Vec3 at{0.0f, 0.0f, 0.0f};
    Enemy& drone = rig.robots->add(drone_type, at, facing(at, feet));

    // Its height over him while in sight and without a token for 2 s.
    constexpr float settle = 2.0f;
    const float attack =
        static_cast<float>(drone.type()->shape_height.value_or(0));
    float since = 0.0f;
    float highest = -std::numeric_limits<float>::max();
    for (int t = 0; t < 60 * 20; ++t) {
        rig.step();
        since = drone.holds_token() || !drone.sees() ? 0.0f : since + dt;
        if (since > settle) {
            highest = std::max(highest, drone.position().y - feet.y);
        }
    }

    std::fprintf(stderr, "tokenless hover: attack %.0f, highest %.0f\n",
                 attack, highest);
    CHECK(highest > -std::numeric_limits<float>::max());
    CHECK(highest < attack + Enemy::flyer_min_alt * 0.5f);
}

// ---------------------------------------------------------------- cover

/// A wall off to one side between him and the robot's flank (tall: a drone
/// flies over most things).
const Box side_wall{{150.0f, 0.0f, -300.0f}, {1200.0f, 3000.0f, -260.0f}};

/// Hurt below 35 %, a drone goes where he cannot see it, holds, then fights
/// on; a hurt T-800 never does.
void hurt_cover_test(const GameData& data, int type, bool hides) {
    const Vec3 feet{0.0f, 0.0f, -1000.0f};
    Rig rig(data, world({side_wall}), RobotAi::Improved, feet);
    rig.robots->set_hold_fire(true);
    Enemy& robot = rig.robots->add(type, Vec3{}, facing(Vec3{}, feet));
    for (int t = 0; t < 60; ++t) {
        rig.step();  // the drone climbs to its height
    }

    CHECK(robot.sees());
    robot.take_damage(Damage{robot.max_hp() * 0.7f, DamageKind::Direct,
                             robot.centre(), true});
    bool covered = false;
    bool hidden = false;
    bool back = false;
    for (int t = 0; t < 60 * 12; ++t) {
        rig.step();
        covered = covered || robot.in_cover();
        hidden = hidden || (robot.in_cover() && !robot.line_of_sight(feet));
        back = back || (covered && !robot.in_cover());
    }

    CHECK(hides == covered);
    CHECK(hides == hidden);
    CHECK(hides == back);
}

// ---------------------------------------------------- the flying mine

/// MAP.282's globe 11 sees the soldier ~400 u off with a low prop (top ~38)
/// between: it slid along the prop and turned away from it for ~9 s, going
/// off only after 12.6 s. It should close in at its speed.
void mine_low_prop_test(const GameData& data) {
    constexpr float quick = 6.0f;
    constexpr int globe_type = 1;
    const std::optional<skynet::formats::MapFile> map = data.load_map(282);
    if (!map) {
        return;
    }
    const std::optional<skynet::formats::WldTerrain> wld = data.load_wld(282);
    auto level = skynet::LevelCollision::build(data, *map,
                                                     wld ? &*wld : nullptr);
    skynet::enemies::EnemyModels models(&data);
    Robots robots(*skynet::data::GameTables::ais(), models, *level.world,
                  nullptr, 3);
    robots.set_ai(RobotAi::Improved);
    robots.set_hold_fire(true);
    robots.populate(*map);
    Enemy* mine = nullptr;
    int seen = 0;
    for (const auto& r : robots.all()) {
        if (r->type_index() == globe_type && seen++ == 11) {
            mine = r.get();
            break;
        }
    }
    CHECK(mine != nullptr);
    if (mine == nullptr) {
        return;
    }

    const Vec3 feet{1857.0f, 16.0f, -1867.0f};
    robots.tick(dt, feet + Vec3{10.0f, 0.0f, 0.0f});
    for (int t = 0; static_cast<float>(t) < quick / dt && mine->alive(); ++t) {
        robots.tick(dt, feet);
    }
    CHECK(!mine->alive());
}

// ---------------------------------------------------- death sounds

/// EnemyKill's explosion (v1.01 0x124793) plays one of the four explosion
/// sounds (0x21 + rand & 3) for the robot itself, as for its segments.
void death_sound_test(const GameData& data) {
    retroeng::audio::Mixer mixer;
    skynet::audio::SoundBank sounds(mixer, [](std::string_view) {
        return std::optional<std::vector<std::uint8_t>>(
            std::vector<std::uint8_t>(64));
    });
    std::vector<skynet::audio::SoundEvent> trace;
    sounds.trace = [&trace](const skynet::audio::SoundEvent& e) {
        trace.push_back(e);
    };

    Rig rig(data, world(), RobotAi::Classic, Vec3{0.0f, 0.0f, -3000.0f});
    rig.robots->sounds = &sounds;
    std::set<char> ids;
    for (int i = 0; i < 24; ++i) {
        const int type = i % 2 == 0 ? drone_type : raptor_type;
        Enemy& robot = rig.robots->add(type, Vec3{});
        const Vec3 centre =
            robot.position() + Vec3{0.0f, robot.body_height() * 0.5f, 0.0f};
        trace.clear();
        robot.take_damage(Damage{robot.max_hp() * 2.0f, DamageKind::Direct,
                                 robot.centre(), true});
        for (const skynet::audio::SoundEvent& e : trace) {
            const bool explosion =
                e.name.size() > 5 &&
                (e.name.rfind("EXPLO", 0) == 0 || e.name.rfind("explo", 0) == 0);
            if (e.position && retroeng::distance(*e.position, centre) < 1.0f &&
                explosion) {
                ids.insert(e.name[5]);
            }
        }
        rig.step();
    }
    CHECK(ids.size() > 1);
}

}  // namespace

TEST_SUITE("robot_combat") {

TEST_CASE("robot_combat: game data") {
    const std::unique_ptr<GameData> data = real_data();
    if (data == nullptr) {
        return;
    }

    hit_band_test(*data);
    reaction_delay_test(*data);
    floor_turret_test(*data, RobotAi::Classic);
    floor_turret_test(*data, RobotAi::Improved);
    aim_under_fire_test(*data);
    fight_save_test(*data);
    load_tokens_test(*data);
    crafted_fight_test(*data);
    five_fire_test(*data);
    near_first_test(*data);
    tokenless_hover_test(*data);
    hurt_cover_test(*data, drone_type, true);
    hurt_cover_test(*data, t800_type, false);
    mine_low_prop_test(*data);
    death_sound_test(*data);
}

}  // TEST_SUITE

}  // namespace skynet_tests
