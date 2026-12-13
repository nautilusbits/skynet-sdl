// Ports of the C# 1.2.0-1.6.2 weapon tests (SkyNet.Game.Tests/Weapons:
// DosLaunchTests, FireRateTests, WeaponKeyTests, ThrownCycleTests,
// BlastPlacementTests, EffectSizeTests, ViewModelEdgeTests, LaserScopeTests,
// ViewModelTests' rate cases and WeaponTests' satchel fuse).

#include "support/test_support.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "retroeng/core/math.h"
#include "retroeng/physics/collision_world.h"
#include "retroeng/physics/triangle_grid.h"
#include "formats/bsa.h"
#include "formats/cfa_file.h"
#include "formats/game_data.h"
#include "formats/palette.h"
#include "render/level.h"
#include "gameplay/weapons/damage.h"
#include "gameplay/weapons/inventory.h"
#include "render/weapons/laser_scope.h"
#include "gameplay/weapons/projectile.h"
#include "render/weapons/view_model.h"
#include "gameplay/weapons/weapon_data.h"
#include "render/weapons/weapon_renderer.h"
#include "gameplay/weapons/weapon_system.h"

namespace skynet_tests {

using retroeng::Vec2;
using retroeng::Vec3;
using retroeng::Vec4;
using retroeng::physics::CollisionWorld;
using retroeng::physics::Triangle;
using retroeng::physics::TriangleGrid;
using skynet::Blast;
using skynet::Damage;
using skynet::Damageable;
using skynet::Look;
using skynet::weapons::EffectKind;
using skynet::weapons::EffectPose;
using skynet::weapons::FireResult;
using skynet::weapons::Inventory;
using skynet::weapons::LaserScope;
using skynet::weapons::Projectile;
using skynet::weapons::ShotReport;
using skynet::weapons::Shooter;
using skynet::weapons::ViewModelAnimation;
using skynet::weapons::ViewModelLayout;
using skynet::weapons::ViewModelState;
using skynet::weapons::WeaponInput;
using skynet::weapons::WeaponRecord;
using skynet::weapons::WeaponRenderer;
using skynet::weapons::WeaponSystem;
using skynet::weapons::WeaponTable;

namespace {

constexpr float dt = 1.0f / 60.0f;
constexpr float half_pi = 1.57079632679f;

/// The installed game's own data, when SKYNET_TEST_DATA names its folder.
std::optional<std::string> test_data_dir() {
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

bool near(float expected, float actual, float tolerance) {
    return std::fabs(expected - actual) <= tolerance;
}

// A target that can be moved after the shot leaves.
class Mover : public Damageable {
public:
    explicit Mover(Vec3 at) : at_(at) {}

    Vec3 centre() const override { return at_; }
    float radius() const override { return 30.0f; }
    bool alive() const override { return true; }
    void take_damage(const Damage& damage) override { hits.push_back(damage); }

    Vec3 at_;
    std::vector<Damage> hits;
};

TriangleGrid quad(Vec3 a, Vec3 b, Vec3 c, Vec3 d, int owner = -1) {
    std::vector<Triangle> triangles;
    triangles.push_back(Triangle{a, b, c, owner});
    triangles.push_back(Triangle{a, c, d, owner});
    return TriangleGrid(std::move(triangles));
}

WeaponInput fire_input() {
    WeaponInput input;
    input.fire = true;
    return input;
}

// ---- DosLaunchTests ---------------------------------------------------------

void throw_falls_at_392_test() {
    const WeaponTable table = WeaponTable::shipped();
    for (const float pitch : {0.0f, 0.5f}) {
        // 0x1263cc: the way is forward minus half the view's down, times
        // +0x18 (500); +0x1c (392) is the fall's acceleration.
        CollisionWorld world;
        WeaponSystem weapons(table, world);
        WeaponInput input;
        input.throw_item = true;
        input.select_thrown = 14;
        weapons.tick(input, Shooter{Vec3{}, 0.0f, pitch, Vec3{}}, dt);
        CHECK_EQ(static_cast<std::size_t>(1), weapons.projectiles().size());
        if (weapons.projectiles().empty()) {
            continue;
        }

        const auto b = WeaponSystem::basis(0.0f, pitch);
        const Vec3 launch = retroeng::normalize(b.forward + b.up * 0.5f) * 500.0f;
        const Vec3 expected = launch - Vec3::unit_y() * (392.0f * dt);
        const Vec3 v = weapons.projectiles()[0].velocity;
        CHECK(near(expected.x, v.x, 2.0f));
        CHECK(near(expected.y, v.y, 2.0f));
        CHECK(near(expected.z, v.z, 2.0f));
    }
}

void launcher_shell_falls_at_392_test() {
    const WeaponTable table = WeaponTable::shipped();
    CollisionWorld world;
    WeaponSystem weapons(table, world);
    weapons.inventory().grant(5);
    weapons.inventory().add_ammo(table.weapons[5].pool, 5);
    CHECK(weapons.inventory().select(5));
    weapons.inventory().tick(1.0f);
    weapons.tick(fire_input(), Shooter{}, dt);
    CHECK_EQ(static_cast<std::size_t>(1), weapons.projectiles().size());
    if (weapons.projectiles().empty()) {
        return;
    }

    const Vec3 v = weapons.projectiles()[0].velocity;
    CHECK(near(0.0f, v.x, 2.0f));
    CHECK(near(-392.0f * dt, v.y, 2.0f));
    CHECK(near(-2200.0f, v.z, 2.0f));
}

std::unique_ptr<WeaponSystem> rocket_in_hand(const WeaponTable& table,
                                             CollisionWorld& world) {
    auto weapons = std::make_unique<WeaponSystem>(table, world);
    weapons->damage_to_enemies = 1.0f;
    weapons->inventory().grant(6);
    weapons->inventory().add_ammo(table.weapons[6].pool, 5);
    CHECK(weapons->inventory().select(6));
    weapons->inventory().tick(1.0f);
    return weapons;
}

void locked_rocket_follows_test() {
    // 0x125bef picks what is under the crosshair; 0x126656 hands it to a
    // rocket of ammo flag 4, which 0x123fdc turns toward it each tick.
    const WeaponTable table = WeaponTable::shipped();
    CollisionWorld world;
    auto weapons = rocket_in_hand(table, world);
    Mover target(Vec3{0.0f, 0.0f, -1500.0f});
    weapons->targets().add(&target);
    weapons->tick(WeaponInput{}, Shooter{}, dt);
    CHECK(weapons->lock() == &target);

    weapons->tick(fire_input(), Shooter{}, dt);
    CHECK_EQ(static_cast<std::size_t>(1), weapons->projectiles().size());
    target.at_ = Vec3{250.0f, 0.0f, -1500.0f};
    for (int i = 0; i < 240 && !weapons->projectiles().empty(); ++i) {
        weapons->tick(WeaponInput{}, Shooter{}, dt);
    }
    CHECK(!target.hits.empty());
}

void unlocked_rocket_flies_straight_test() {
    const WeaponTable table = WeaponTable::shipped();
    CollisionWorld world;
    auto weapons = rocket_in_hand(table, world);
    Mover target(Vec3{250.0f, 0.0f, -1500.0f});
    weapons->targets().add(&target);
    weapons->tick(fire_input(), Shooter{}, dt);
    CHECK(weapons->lock() == nullptr);
    for (int i = 0; i < 240 && !weapons->projectiles().empty(); ++i) {
        weapons->tick(WeaponInput{}, Shooter{}, dt);
    }
    CHECK(target.hits.empty());
}

void only_steered_rocket_locks_test() {
    const WeaponTable table = WeaponTable::shipped();
    CollisionWorld world;
    WeaponSystem weapons(table, world);
    Mover target(Vec3{0.0f, 0.0f, -800.0f});
    weapons.targets().add(&target);
    weapons.tick(WeaponInput{}, Shooter{}, dt);
    CHECK(weapons.lock() == nullptr);  // the UZI
}

// ---- WeaponTests: the satchel's fuse ----------------------------------------

void satchel_fuse_test() {
    // DOS (v1.01 0x1234b6): ammo type 20 lands as a sprite and queues its
    // explosion with the effect clock at -360 << 4, run at 0x180 a second:
    // it goes off 15 s after landing.
    const WeaponTable table = WeaponTable::shipped();
    CollisionWorld world;
    TriangleGrid floor = quad(Vec3{-1000.0f, -50.0f, -1000.0f},
                              Vec3{-1000.0f, -50.0f, 1000.0f},
                              Vec3{1000.0f, -50.0f, 1000.0f},
                              Vec3{1000.0f, -50.0f, -1000.0f});
    world.add(floor);
    WeaponSystem weapons(table, world);
    std::vector<float> bursts;
    float time = 0.0f;
    weapons.reported = [&](const ShotReport& r) {
        if (std::string(r.what) == "burst") {
            bursts.push_back(time);
        }
    };
    const Shooter shooter{Vec3{}, -half_pi, 0.0f, Vec3{}};
    WeaponInput input;
    input.throw_item = true;
    input.select_thrown = 19;
    weapons.tick(input, shooter, dt);
    CHECK_EQ(static_cast<std::size_t>(1), weapons.projectiles().size());

    float landed = -1.0f;
    for (int i = 0; i < 20 * 60 && bursts.empty(); ++i) {
        time += dt;
        weapons.tick(WeaponInput{}, shooter, dt);
        if (landed < 0.0f && !weapons.projectiles().empty() &&
            weapons.projectiles()[0].velocity == Vec3::zero()) {
            landed = time;
            CHECK(weapons.projectiles()[0].position.y >= -50.0f);
        }
    }

    CHECK((landed > 0.0f && landed < 1.0f));
    CHECK_EQ(static_cast<std::size_t>(1), bursts.size());
    if (!bursts.empty()) {
        CHECK(near(15.0f, bursts[0] - landed, 0.05f));
    }
    CHECK(weapons.projectiles().empty());
}

// ---- FireRateTests ----------------------------------------------------------

constexpr int dos_fps = 35;
constexpr int frame_time = 0x1000000 / (dos_fps << 8);

// DOS's frames between shots, as its loop counts them.
int dos_frames(int rate) {
    int cooldown = 0x10000 / rate;
    int frames = 0;
    while (cooldown >= 1) {
        cooldown -= frame_time;
        ++frames;
    }
    return frames;
}

void dos_gap_is_whole_frames_test() {
    // Rate -> frames: UZI 5 -> 8, laser 6 -> 6, plasma 3 -> 12, super UZI 20 -> 2.
    const std::pair<int, int> cases[] = {{1, 36}, {2, 18}, {3, 12}, {4, 9},
                                         {5, 8},  {6, 6},  {8, 5},  {20, 2}};
    for (const auto& [rate, frames] : cases) {
        CHECK_EQ(frames, dos_frames(rate));
        const WeaponRecord record(0, "", 0, 0, 0, rate, 0, 0, 0, -1, -1, 0,
                                  -1, -1, 0, 0);
        CHECK(near(static_cast<float>(frames) / dos_fps, record.cooldown(), 1e-5f));
    }
}

void held_trigger_fires_as_dos_test() {
    // Every on-foot gun held for 7 s at 60 Hz fires as often as DOS's 245
    // frames do (+/-1 at the ends).
    constexpr int seconds = 7;
    const WeaponTable table = WeaponTable::shipped();
    for (int record = 0; record <= 12; ++record) {
        Inventory inv(table);
        inv.grant(record);
        inv.select(record);
        const WeaponRecord& w = table.weapons[static_cast<std::size_t>(record)];
        inv.add_ammo(w.pool, 100000);
        int shots = 0;
        for (int tick = 0; tick < seconds * 60; ++tick) {
            inv.tick(dt);
            shots += inv.try_fire(record) == FireResult::Fired ? 1 : 0;
        }

        const int dos = (seconds * dos_fps - 1) / dos_frames(w.rate) + 1;
        CHECK((shots >= dos - 1 && shots <= dos + 1));
    }
}

// ---- WeaponKeyTests / ThrownCycleTests --------------------------------------

void group_skips_unowned_and_held_test() {
    // The SkyNET start kit: PIPE, UZI, ASSAULT RIFLE, SHOTGUN, LASER RIFLE.
    Inventory inv(WeaponTable::shipped());
    for (const int r : {0, 1, 2, 4, 7}) {
        inv.grant(r);
    }
    CHECK_EQ(1, inv.primary());
    std::vector<int> seen;
    for (int i = 0; i < 3; ++i) {
        CHECK(inv.select_group(1));
        seen.push_back(inv.primary());
        inv.tick(1.0f);
    }
    // MACHINE GUN and SUPER UZI not owned: ASSAULT RIFLE, UZI, ASSAULT RIFLE.
    CHECK(seen == (std::vector<int>{2, 1, 2}));
}

void key_seven_cycles_plasmas_test() {
    const WeaponTable table = WeaponTable::shipped();
    CollisionWorld world;
    WeaponSystem weapons(table, world);
    for (const int r : {9, 10, 11}) {
        weapons.inventory().grant(r);
    }
    std::vector<int> seen;
    for (int i = 0; i < 4; ++i) {
        WeaponInput input;
        input.group = 6;
        weapons.tick(input, Shooter{}, dt);
        weapons.inventory().tick(1.0f);
        seen.push_back(weapons.inventory().primary());
    }
    // Cannon, rifle, pistol, then round again.
    CHECK(seen == (std::vector<int>{11, 10, 9, 11}));
}

void keys_group_the_guns_test() {
    Inventory inv(WeaponTable::shipped());
    for (int r = 0; r <= 12; ++r) {
        inv.grant(r);
    }
    const int firsts[] = {0, 3, 4, 5, 6, 8, 11};
    for (int key = 0; key < 7; ++key) {
        inv.select_group(key);
        inv.tick(1.0f);
        CHECK_EQ(firsts[key], inv.primary());
    }
    CHECK(!inv.select_group(7));
}

void cycle_thrown_skips_empty_test() {
    constexpr int grenade = 16;
    const WeaponTable table = WeaponTable::shipped();
    Inventory inv(table);
    for (const int r : Inventory::throw_keys) {
        inv.grant(r);
        inv.add_ammo(table.weapons[static_cast<std::size_t>(r)].pool, 99);
    }
    inv.add_ammo(table.weapons[grenade].pool, -999);

    // F1-F5 order 15, 14, 16, 18, 19: the grenade skipped, 19 wraps to 15.
    std::vector<int> seen;
    for (int i = 0; i < 4; ++i) {
        CHECK(inv.cycle_thrown());
        seen.push_back(inv.thrown());
        inv.tick(Inventory::switch_lock);
    }
    CHECK(seen == (std::vector<int>{14, 18, 19, 15}));
}

// ---- BlastPlacementTests ----------------------------------------------------

void blast_placement_test() {
    CHECK(Blast::placement(Vec3{100.0f, 0.0f, 0.0f}, Vec3{0.0f, -300.0f, 0.0f},
                           {}) == (Vec3{100.0f, 50.0f, 0.0f}));

    // A rocket skimming the ground: the step back lands under it, the
    // terrain lifts it.
    const Vec3 lifted = Blast::placement(Vec3{0.0f, 10.0f, 0.0f},
                                         Vec3{0.0f, 30.0f, -40.0f},
                                         [](float, float) { return 20.0f; });
    CHECK(near(0.0f, lifted.x, 1e-4f));
    CHECK(near(28.0f, lifted.y, 1e-4f));
    CHECK(near(40.0f, lifted.z, 1e-4f));

    CHECK(Blast::placement(Vec3{1.0f, 2.0f, 3.0f}, Vec3::zero(), {}) ==
          (Vec3{1.0f, 2.0f, 3.0f}));

    // A map record pads with its radius (FUN_00124886).
    CHECK(near(100.0f * (100.0f - 50.0f + 150.0f) / 100.0f,
               Blast::damage(100.0f, 50.0f, 150.0f), 1e-3f));
    CHECK(near(200.0f, Blast::reach(100.0f, 150.0f), 1e-4f));
}

// ---- EffectSizeTests --------------------------------------------------------

void bullet_puff_dos_size_test() {
    const WeaponTable table = WeaponTable::shipped();
    CollisionWorld world;
    TriangleGrid wall = quad(Vec3{300.0f, -1000.0f, -1000.0f},
                             Vec3{300.0f, -1000.0f, 1000.0f},
                             Vec3{300.0f, 1000.0f, 1000.0f},
                             Vec3{300.0f, 1000.0f, -1000.0f}, 7);
    world.add(wall);
    WeaponSystem weapons(table, world);
    WeaponInput input = fire_input();
    input.select = 1;
    for (int i = 0; i < 8; ++i) {
        weapons.tick(i == 0 ? input : WeaponInput{},
                     Shooter{Vec3{}, -half_pi, 0.0f, Vec3{}}, dt);
    }

    int puffs = 0;
    const auto& ammo = table.ammo[static_cast<std::size_t>(table.weapons[1].ammo_type)];
    for (const auto& e : weapons.effects()) {
        if (e.kind != EffectKind::Impact) {
            continue;
        }
        ++puffs;
        CHECK(near(static_cast<float>(ammo.effect_size) / 256.0f, e.dos_scale, 1e-6f));
    }
    CHECK_EQ(1, puffs);
}

void effect_scale_by_look_test() {
    EffectPose e;
    e.kind = EffectKind::Impact;
    e.bank = 365;
    e.size = 120.0f;
    e.dos_scale = 0.5f;
    CHECK(near(0.5f, WeaponRenderer::effect_scale(e, 57, Look::Original), 1e-6f));
    CHECK(near(120.0f / 57.0f, WeaponRenderer::effect_scale(e, 57, Look::Enhanced), 1e-6f));
    e.dos_scale = 0.0f;
    CHECK(near(120.0f / 57.0f, WeaponRenderer::effect_scale(e, 57, Look::Original), 1e-6f));
}

void near_effect_pushed_out_test() {
    // DOS FUN_0012420f: an effect nearer the eye than 12 is pushed out to it.
    const WeaponTable table = WeaponTable::shipped();
    CollisionWorld world;
    WeaponSystem weapons(table, world);
    weapons.tick(WeaponInput{}, Shooter{}, dt);
    weapons.explosion(Vec3{0.0f, 0.0f, -5.0f}, 358, 100.0f, 0.25f);
    CHECK(!weapons.effects().empty());
    if (!weapons.effects().empty()) {
        const auto& e = weapons.effects().back();
        CHECK(near(-WeaponSystem::near_min, e.position.z, 1e-4f));
        CHECK(near(0.25f, e.dos_scale, 1e-6f));
    }
}

// ---- body spheres (TurretPlacementTests' soldier part) ----------------------

class Soldier : public Damageable {
public:
    Vec3 centre() const override { return Vec3{0.0f, 38.0f, 0.0f}; }
    float radius() const override { return 0.0f; }
    bool alive() const override { return true; }
    void take_damage(const Damage&) override { ++hits; }
    int hits = 0;
};

void robot_shot_strikes_body_spheres_test() {
    // DOS's soldier: three spheres of 15 under his eye (75 over the feet).
    const WeaponTable table = WeaponTable::shipped();
    CollisionWorld world;
    WeaponSystem weapons(table, world);
    Soldier soldier;
    weapons.player = &soldier;
    Mover robot(Vec3{0.0f, 0.0f, -2000.0f});
    const auto& ammo = table.ammo[1];

    // At the eye's height: struck; over the head (90): missed.
    weapons.enemy_fire(robot, ammo, Vec3{0.0f, 68.0f, -500.0f},
                       Vec3{0.0f, 0.0f, 1.0f}, 1000.0f);
    weapons.enemy_fire(robot, ammo, Vec3{0.0f, 90.0f, -500.0f},
                       Vec3{0.0f, 0.0f, 1.0f}, 1000.0f);
    for (int i = 0; i < 60; ++i) {
        weapons.tick(WeaponInput{}, Shooter{Vec3{0.0f, 75.0f, 0.0f}, 0.0f, 0.0f, Vec3{}}, dt);
    }
    CHECK_EQ(1, soldier.hits);
}

// ---- Projectile::steer ------------------------------------------------------

void steer_turns_at_most_its_rate_test() {
    const Vec3 v{0.0f, 0.0f, -1000.0f};
    const Vec3 turned = Projectile::steer(Vec3{}, v, Vec3{1000.0f, 0.0f, 0.0f}, dt);
    CHECK(near(1000.0f, turned.length(), 1e-2f));
    const float angle = std::acos(retroeng::dot(retroeng::normalize(turned),
                                                Vec3{0.0f, 0.0f, -1.0f}));
    CHECK(near(Projectile::steer_rate * dt, angle, 1e-3f));
    CHECK(turned.x > 0.0f);
    // Dead ahead: no turn.
    CHECK(Projectile::steer(Vec3{}, v, Vec3{0.0f, 0.0f, -500.0f}, dt) == v);
}

// ---- LaserScopeTests --------------------------------------------------------

void laser_scope_shown_test() {
    ViewModelState state;
    state.record = LaserScope::record;
    CHECK(LaserScope::shown(state));
    state.record = 8;
    CHECK(!LaserScope::shown(state));
    state.record = LaserScope::record;
    state.on_foot = false;
    CHECK(!LaserScope::shown(state));
    state.on_foot = true;
    state.hidden = true;
    CHECK(!LaserScope::shown(state));
    state.hidden = false;
    state.rocket_eye = true;
    CHECK(!LaserScope::shown(state));
}

void laser_scope_covered_test() {
    // The live picture draws over the whole canvas: none under a menu (#86).
    using skynet::weapons::ScopeCover;
    ViewModelState state;
    state.record = LaserScope::record;
    CHECK(LaserScope::live(state, ScopeCover::None));
    CHECK(!LaserScope::live(state, ScopeCover::Screen));
    state.record = 8;
    CHECK(!LaserScope::live(state, ScopeCover::None));
}

void laser_scope_area_test() {
    using skynet::HudArtSet;
    const int cases[][3] = {{0, 79, 17}, {1, 88, 20}, {2, 79, 17}, {3, 88, 20}, {9, 88, 20}};
    for (const auto& c : cases) {
        const retroeng::render::Rect r = LaserScope::area(c[0], HudArtSet::LowRes);
        CHECK((r.x == c[1] && r.y == c[2] && r.width == 44 && r.height == 30));
    }
    const retroeng::render::Rect hires = LaserScope::area(0, HudArtSet::HiRes);
    CHECK((hires.x == 77 && hires.y == 14 && hires.width == 44 && hires.height == 30));
}

void laser_scope_remap_test() {
    // FUN_00137100: clamp(0xbe - avg(r, g, b) * 2/5, 0xb2, 0xbe) on 6 bits.
    const int cases[][4] = {{0, 0, 0, 0xbe}, {63, 63, 63, 0xb2}, {20, 20, 20, 0xb6},
                            {0, 0, 63, 0xb6}, {30, 30, 30, 0xb2}};
    for (const auto& c : cases) {
        std::vector<std::uint8_t> raw(skynet::formats::Palette::raw_size, 0);
        raw[3] = static_cast<std::uint8_t>(c[0]);
        raw[4] = static_cast<std::uint8_t>(c[1]);
        raw[5] = static_cast<std::uint8_t>(c[2]);
        const auto palette = skynet::formats::Palette::parse(raw);
        CHECK(palette.has_value());
        if (!palette) {
            continue;
        }
        const auto remap = LaserScope::remap(*palette);
        CHECK_EQ(c[3], static_cast<int>(remap[1]));
        CHECK_EQ(0xbe, static_cast<int>(remap[0]));
        CHECK_EQ(remap[skynet::Level::night_sky_index],
                 LaserScope::background(*palette));
    }
}

void laser_scope_magnify_test() {
    // Issue #18: the scope magnifies about the crosshair.
    const float cases[][4] = {{1280, 720, 640, 280}, {790, 498, 395, 194}, {800, 600, 400, 300}};
    const Vec2 scope{88.0f, 72.0f};
    for (const auto& c : cases) {
        const int width = static_cast<int>(c[0]);
        const int height = static_cast<int>(c[1]);
        const retroeng::Mat4 zoom =
            LaserScope::magnify(Vec2{c[2], c[3]}, width, height, scope);
        const auto to_scope = [&](float px, float py) {
            constexpr float w = 3.0f;
            const Vec4 clip{(2.0f * px / c[0] - 1.0f) * w, (1.0f - 2.0f * py / c[1]) * w, 0.0f, w};
            const Vec4 to = retroeng::transform(clip, zoom);
            return Vec2{to.x / to.w, to.y / to.w};
        };
        const Vec2 centre = to_scope(c[2], c[3]);
        CHECK((near(0.0f, centre.x, 1e-4f) && near(0.0f, centre.y, 1e-4f)));
        const Vec2 right = to_scope(c[2] + scope.x / (2.0f * LaserScope::zoom), c[3]);
        CHECK((near(1.0f, right.x, 1e-4f) && near(0.0f, right.y, 1e-4f)));
        const Vec2 down = to_scope(c[2], c[3] + scope.y / (2.0f * LaserScope::zoom));
        CHECK((near(0.0f, down.x, 1e-4f) && near(-1.0f, down.y, 1e-4f)));
    }
}

// ---- ViewModelTests (rate) / ViewModelEdgeTests -----------------------------

void anim_plays_at_record_rate_test() {
    // DOS (FUN_00125deb): frame = rate (+0x2c) * t from 0; the last frame
    // done, back to 0.
    CHECK_EQ(0, ViewModelAnimation::frame_at(0.0f, 13.0f, 4));
    CHECK_EQ(0, ViewModelAnimation::frame_at(0.076f, 13.0f, 4));
    CHECK_EQ(1, ViewModelAnimation::frame_at(0.078f, 13.0f, 4));
    CHECK_EQ(3, ViewModelAnimation::frame_at(0.3f, 13.0f, 4));
    CHECK_EQ(0, ViewModelAnimation::frame_at(0.31f, 13.0f, 4));
    CHECK_EQ(0, ViewModelAnimation::frame_at(0.01f, 13.0f, 1));
    CHECK(ViewModelAnimation::anim_fps(1) == 16.0f);
    CHECK(ViewModelAnimation::anim_fps(7) == 13.0f);
    CHECK(ViewModelAnimation::anim_fps(13) == ViewModelAnimation::scanner_fps);
}

void held_laser_jumps_once_a_shot_test() {
    // The laser rifle fires every 6 DOS frames: 0, 1, 2 and the next shot
    // starts over, so the gun and its scope jump once a shot.
    ViewModelAnimation a;
    const float cooldown = 6.0f / 35.0f;
    a.tick(dt, LaserScope::record, 4, cooldown);
    std::vector<int> seen;
    for (int shot = 0; shot < 3; ++shot) {
        a.fire();
        for (int t = 0; t < 10; ++t) {
            a.tick(dt, LaserScope::record, 4, cooldown);
            seen.push_back(a.frame());
        }
    }
    CHECK_EQ(0, seen[0]);
    int jumps = 0;
    for (std::size_t i = 0; i + 1 < seen.size(); ++i) {
        CHECK(seen[i] != 3);
        jumps += seen[i] != 1 && seen[i + 1] == 1 ? 1 : 0;
    }
    CHECK_EQ(3, jumps);
}

void edge_fill_test() {
    constexpr int rocket_x = 175;
    constexpr int plasma_x = 128;
    for (const auto& size : {std::pair<int, int>{1920, 1080}, {2560, 1080}, {3440, 1440}}) {
        const auto gun = ViewModelLayout::place(size.first, size.second, rocket_x, 158, 147);
        const auto fill = ViewModelLayout::edge_fill(gun, size.first);
        CHECK(fill.has_value());
        if (fill) {
            CHECK(near(gun.x + gun.width, fill->x, 1e-3f));
            CHECK(near(static_cast<float>(size.first), fill->x + fill->width, 1e-3f));
            CHECK(near(gun.y, fill->y, 1e-3f));
            CHECK(near(gun.height, fill->height, 1e-3f));
        }
    }
    CHECK(!ViewModelLayout::edge_fill(ViewModelLayout::place(1920, 1080, plasma_x, 216, 98), 1920));
    CHECK(!ViewModelLayout::edge_fill(ViewModelLayout::place(1280, 960, rocket_x, 158, 147), 1280));

    // Half the last column opaque or more: a hard cut.
    const std::vector<std::uint8_t> cut{0, 5, 0, 5, 0, 0};
    CHECK(ViewModelLayout::hard_cut(cut.data(), cut.size(), 2, 3));
    const std::vector<std::uint8_t> soft{0, 5, 0, 0, 0, 0};
    CHECK(!ViewModelLayout::hard_cut(soft.data(), soft.size(), 2, 3));
}

// ---- ViewModelEdgeTests (installed game data) -------------

void hard_cut_on_game_data_test() {
    const std::optional<std::string> dir = test_data_dir();
    if (!dir) {
        return;
    }
    const std::unique_ptr<skynet::formats::GameData> data =
        skynet::formats::GameData::open(*dir);
    if (!data) {
        return;
    }
    const std::unique_ptr<skynet::formats::BsaArchive> bsa =
        data->open_archive("MDMDIMGS.BSA");
    if (!bsa) {
        return;
    }

    std::vector<int> cut;
    for (int record = 0; record <= WeaponTable::motion_detector; ++record) {
        const auto bytes = bsa->read(*ViewModelLayout::cfa_name(record));
        if (!bytes) {
            continue;
        }
        const auto cfa = skynet::formats::CfaFile::parse(*bytes);
        if (!cfa) {
            continue;
        }

        const auto& rest = cfa->frames()[0];
        if (ViewModelLayout::hard_cut(rest.data(), rest.size(), cfa->width(), cfa->height())) {
            cut.push_back(record);
        }
    }
    CHECK(cut == (std::vector<int>{6, 11}));
}

// ---- Player-side parity (out of the v1.01 audit) ----------------------------

/// A target that logs when it is struck, by the time `clock` reads.
class Clocked : public Damageable {
public:
    Clocked(Vec3 at, const float& clock) : at_(at), clock_(&clock) {}

    Vec3 centre() const override { return at_; }
    float radius() const override { return 30.0f; }
    bool alive() const override { return true; }
    void take_damage(const Damage& damage) override {
        hits.push_back(damage);
        times.push_back(*clock_);
    }

    Vec3 at_;
    const float* clock_;
    std::vector<Damage> hits;
    std::vector<float> times;
};

std::unique_ptr<WeaponSystem> gun_in_hand(const WeaponTable& table,
                                          CollisionWorld& world, int record) {
    auto weapons = std::make_unique<WeaponSystem>(table, world);
    weapons->damage_to_enemies = 1.0f;
    weapons->inventory().grant(record);
    weapons->inventory().add_ammo(
        table.weapons[static_cast<std::size_t>(record)].pool, 50);
    weapons->inventory().select(record);
    weapons->inventory().tick(1.0f);
    return weapons;
}

void dry_click_at_weapon_rate_test() {
    // 0x1261b1 re-arms +0x28 = 0x10000 / rate before the ammo check
    // (0x1265e1): an empty UZI clicks at its own 8 frames.
    const WeaponTable table = WeaponTable::shipped();
    Inventory inv(table);
    inv.add_ammo(table.weapons[1].pool, -100000);
    CHECK(inv.try_fire(1) == FireResult::Dry);
    CHECK(near(table.weapons[1].cooldown(), inv.fire_cooldown(), 1e-4f));
}

void cooldown_per_weapon_test() {
    // 0x125b76 counts down +0x28 of the held records only, each record its
    // own; 0x1259c6 refuses a switch 0x13 ticks of 70 Hz after the last.
    const WeaponTable table = WeaponTable::shipped();
    Inventory inv(table);
    inv.grant(6);
    inv.add_ammo(table.weapons[6].pool, 5);
    CHECK(inv.select(6));
    inv.tick(1.0f);
    CHECK(inv.try_fire(6) == FireResult::Fired);

    // The UZI fires at once: the rocket's wait is the rocket's.
    inv.tick(0.3f);
    CHECK(inv.select(1));
    CHECK(inv.try_fire(1) == FireResult::Fired);

    // Too soon after that switch; then the rocket's wait stood still while
    // the UZI was held.
    inv.tick(0.1f);
    CHECK(!inv.select(6));
    inv.tick(2.0f);
    CHECK(inv.select(6));
    CHECK(inv.try_fire(6) == FireResult::Cooling);
}

void lobbed_shell_has_no_fuse_test() {
    // 0x12311f: a gravity body bursts on contact or fades past 6000; ammo
    // +0x18 is only the explosion's light (0x1234b1), no fuse.
    const WeaponTable table = WeaponTable::shipped();
    CollisionWorld world;
    auto weapons = gun_in_hand(table, world, 5);
    int bursts = 0;
    weapons->reported = [&bursts](const ShotReport& r) {
        bursts += std::string(r.what) == "burst" ? 1 : 0;
    };
    const Shooter up{Vec3{}, 0.0f, 1.4f, Vec3{}};
    weapons->tick(fire_input(), up, dt);
    CHECK_EQ(static_cast<std::size_t>(1), weapons->projectiles().size());
    // Past the old 3.4 s fuse, short of 6000 from the launch.
    for (int i = 0; i < 216; ++i) {
        weapons->tick(WeaponInput{}, up, dt);
    }
    CHECK_EQ(0, bursts);
    CHECK_EQ(static_cast<std::size_t>(1), weapons->projectiles().size());
}

void blast_lags_impact_test() {
    // 0x12420f queues the explosion at 0; 0x12433a adds 0x180 a second and
    // blasts at 0x90: 0.375 s after the impact.
    const WeaponTable table = WeaponTable::shipped();
    CollisionWorld world;
    TriangleGrid wall = quad(Vec3{-1000.0f, -1000.0f, -600.0f},
                             Vec3{1000.0f, -1000.0f, -600.0f},
                             Vec3{1000.0f, 1000.0f, -600.0f},
                             Vec3{-1000.0f, 1000.0f, -600.0f});
    world.add(wall);
    float clock = 0.0f;
    Clocked target(Vec3{150.0f, 0.0f, -540.0f}, clock);
    auto weapons = gun_in_hand(table, world, 6);
    weapons->targets().add(&target);
    float impact = -1.0f;
    weapons->reported = [&](const ShotReport& r) {
        if (std::string(r.what) == "impact" && impact < 0.0f) {
            impact = clock;
        }
    };
    weapons->tick(fire_input(), Shooter{}, dt);
    for (int i = 0; i < 3 * 60; ++i) {
        clock += dt;
        weapons->tick(WeaponInput{}, Shooter{}, dt);
    }
    CHECK(impact > 0.0f);
    CHECK_EQ(static_cast<std::size_t>(1), target.times.size());
    if (!target.times.empty()) {
        CHECK(near(0.375f, target.times[0] - impact, dt + 1e-3f));
    }
}

void satchel_blast_tail_test() {
    // The satchel's clock starts at -360 << 4 and blasts at 0x90: 15.375 s.
    const WeaponTable table = WeaponTable::shipped();
    CollisionWorld world;
    TriangleGrid floor = quad(Vec3{-1000.0f, -50.0f, -1000.0f},
                              Vec3{-1000.0f, -50.0f, 1000.0f},
                              Vec3{1000.0f, -50.0f, 1000.0f},
                              Vec3{1000.0f, -50.0f, -1000.0f});
    world.add(floor);
    WeaponSystem weapons(table, world);
    float clock = 0.0f;
    float landed = -1.0f;
    float burst = -1.0f;
    weapons.reported = [&](const ShotReport& r) {
        if (std::string(r.what) == "burst") {
            burst = clock;
        }
    };
    const Shooter shooter{Vec3{}, -half_pi, 0.0f, Vec3{}};
    WeaponInput input;
    input.throw_item = true;
    input.select_thrown = 19;
    weapons.tick(input, shooter, dt);
    Clocked target(Vec3{0.0f, 0.0f, 0.0f}, clock);
    for (int i = 0; i < 20 * 60; ++i) {
        clock += dt;
        weapons.tick(WeaponInput{}, shooter, dt);
        if (landed < 0.0f && !weapons.projectiles().empty() &&
            weapons.projectiles()[0].velocity == Vec3::zero()) {
            landed = clock;
            target.at_ = weapons.projectiles()[0].position + Vec3{60.0f, 0.0f, 0.0f};
            weapons.targets().add(&target);
        }
    }
    CHECK(landed > 0.0f);
    CHECK(near(15.0f, burst - landed, 0.05f));
    CHECK_EQ(static_cast<std::size_t>(1), target.times.size());
    if (!target.times.empty()) {
        CHECK(near(15.375f, target.times[0] - landed, 0.05f));
    }
}

void bullets_fly_test() {
    // 0x1261b1 -> 0x122f64: a bullet is a shot in flight at +0x18 (4500)
    // that 0x12311f drops past 6000 from its launch.
    const WeaponTable table = WeaponTable::shipped();
    CollisionWorld world;
    float clock = 0.0f;
    Clocked near_one(Vec3{0.0f, 0.0f, -2250.0f}, clock);
    auto weapons = gun_in_hand(table, world, 1);
    weapons->targets().add(&near_one);
    weapons->tick(fire_input(), Shooter{}, dt);
    CHECK(near_one.times.empty());
    for (int i = 0; i < 60; ++i) {
        clock += dt;
        weapons->tick(WeaponInput{}, Shooter{}, dt);
    }
    CHECK_EQ(static_cast<std::size_t>(1), near_one.times.size());
    if (!near_one.times.empty()) {
        CHECK(near(2200.0f / 4500.0f, near_one.times[0], 2.0f * dt));
    }

    Clocked far_one(Vec3{0.0f, 0.0f, -7000.0f}, clock);
    auto far_gun = gun_in_hand(table, world, 1);
    far_gun->targets().add(&far_one);
    far_gun->tick(fire_input(), Shooter{}, dt);
    for (int i = 0; i < 3 * 60; ++i) {
        far_gun->tick(WeaponInput{}, Shooter{}, dt);
    }
    CHECK(far_one.times.empty());
    CHECK(far_gun->projectiles().empty());
}

void pipe_swing_flies_test() {
    // Pipe ammo 17: 500 u/s from its muzzle (-10, 10, 30 + 20), gone past
    // +0x24 (120) from the launch (0x123282).
    const WeaponTable table = WeaponTable::shipped();
    CollisionWorld world;
    float clock = 0.0f;
    Clocked target(Vec3{0.0f, -10.0f, -110.0f}, clock);
    auto weapons = gun_in_hand(table, world, 0);
    weapons->targets().add(&target);
    weapons->tick(fire_input(), Shooter{}, dt);
    CHECK(target.times.empty());
    for (int i = 0; i < 30; ++i) {
        clock += dt;
        weapons->tick(WeaponInput{}, Shooter{}, dt);
    }
    CHECK_EQ(static_cast<std::size_t>(1), target.times.size());
    CHECK(weapons->projectiles().empty());
}

void recoil_kicks_the_view_test() {
    // 0x12621e: the view direction x weapon +0x20 (rocket -30) into 0x3905b,
    // which 0x117d1a winds back at 80 u/s.
    const WeaponTable table = WeaponTable::shipped();
    CHECK_EQ(-30, table.weapons[6].recoil);
    CHECK_EQ(-10, table.weapons[4].recoil);
    CHECK_EQ(0, table.weapons[7].recoil);
    CollisionWorld world;
    auto weapons = gun_in_hand(table, world, 6);
    weapons->tick(fire_input(), Shooter{}, dt);
    CHECK(near(30.0f - 80.0f * dt, weapons->recoil().z, 1e-3f));
    for (int i = 0; i < 60; ++i) {
        weapons->tick(WeaponInput{}, Shooter{}, dt);
    }
    CHECK(near(0.0f, weapons->recoil().length(), 1e-4f));
}


}  // namespace

TEST_SUITE("weapons_dos") {

TEST_CASE("weapons_dos: throw falls at 392 test") {
    throw_falls_at_392_test();
}

TEST_CASE("weapons_dos: launcher shell falls at 392 test") {
    launcher_shell_falls_at_392_test();
}

TEST_CASE("weapons_dos: locked rocket follows test") {
    locked_rocket_follows_test();
}

TEST_CASE("weapons_dos: unlocked rocket flies straight test") {
    unlocked_rocket_flies_straight_test();
}

TEST_CASE("weapons_dos: only steered rocket locks test") {
    only_steered_rocket_locks_test();
}

TEST_CASE("weapons_dos: satchel fuse test") {
    satchel_fuse_test();
}

TEST_CASE("weapons_dos: dos gap is whole frames test") {
    dos_gap_is_whole_frames_test();
}

TEST_CASE("weapons_dos: held trigger fires as dos test") {
    held_trigger_fires_as_dos_test();
}

TEST_CASE("weapons_dos: group skips unowned and held test") {
    group_skips_unowned_and_held_test();
}

TEST_CASE("weapons_dos: key seven cycles plasmas test") {
    key_seven_cycles_plasmas_test();
}

TEST_CASE("weapons_dos: keys group the guns test") {
    keys_group_the_guns_test();
}

TEST_CASE("weapons_dos: cycle thrown skips empty test") {
    cycle_thrown_skips_empty_test();
}

TEST_CASE("weapons_dos: blast placement test") {
    blast_placement_test();
}

TEST_CASE("weapons_dos: bullet puff dos size test") {
    bullet_puff_dos_size_test();
}

TEST_CASE("weapons_dos: effect scale by look test") {
    effect_scale_by_look_test();
}

TEST_CASE("weapons_dos: near effect pushed out test") {
    near_effect_pushed_out_test();
}

TEST_CASE("weapons_dos: robot shot strikes body spheres test") {
    robot_shot_strikes_body_spheres_test();
}

TEST_CASE("weapons_dos: steer turns at most its rate test") {
    steer_turns_at_most_its_rate_test();
}

TEST_CASE("weapons_dos: laser scope shown test") {
    laser_scope_shown_test();
}

TEST_CASE("weapons_dos: laser scope covered test") {
    laser_scope_covered_test();
}

TEST_CASE("weapons_dos: laser scope area test") {
    laser_scope_area_test();
}

TEST_CASE("weapons_dos: laser scope remap test") {
    laser_scope_remap_test();
}

TEST_CASE("weapons_dos: laser scope magnify test") {
    laser_scope_magnify_test();
}

TEST_CASE("weapons_dos: anim plays at record rate test") {
    anim_plays_at_record_rate_test();
}

TEST_CASE("weapons_dos: held laser jumps once a shot test") {
    held_laser_jumps_once_a_shot_test();
}

TEST_CASE("weapons_dos: edge fill test") {
    edge_fill_test();
}

TEST_CASE("weapons_dos: hard cut on game data test") {
    hard_cut_on_game_data_test();
}

TEST_CASE("weapons_dos: dry click at weapon rate test") {
    dry_click_at_weapon_rate_test();
}

TEST_CASE("weapons_dos: cooldown per weapon test") {
    cooldown_per_weapon_test();
}

TEST_CASE("weapons_dos: lobbed shell has no fuse test") {
    lobbed_shell_has_no_fuse_test();
}

TEST_CASE("weapons_dos: blast lags impact test") {
    blast_lags_impact_test();
}

TEST_CASE("weapons_dos: satchel blast tail test") {
    satchel_blast_tail_test();
}

TEST_CASE("weapons_dos: bullets fly test") {
    bullets_fly_test();
}

TEST_CASE("weapons_dos: pipe swing flies test") {
    pipe_swing_flies_test();
}

TEST_CASE("weapons_dos: recoil kicks the view test") {
    recoil_kicks_the_view_test();
}

}  // TEST_SUITE

}  // namespace skynet_tests
