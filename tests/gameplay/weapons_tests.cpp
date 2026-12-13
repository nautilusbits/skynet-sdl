#include "support/test_support.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "retroeng/core/math.h"
#include "retroeng/physics/collision_world.h"
#include "retroeng/physics/triangle_grid.h"
#include "retroeng/platform/window.h"
#include "retroeng/render/renderer.h"
#include "data/game_tables.h"
#include "formats/game_data.h"
#include "gameplay/hud/hud_layout.h"
#include "render/weapons/view_model_models.h"
#include "gameplay/weapons/damage.h"
#include "gameplay/weapons/impact_pieces.h"
#include "gameplay/weapons/inventory.h"
#include "gameplay/weapons/projectile.h"
#include "render/weapons/view_model.h"
#include "render/weapons/view_model_motion.h"
#include "gameplay/weapons/weapon_data.h"
#include "gameplay/weapons/weapon_system.h"

namespace skynet_tests {

using retroeng::Vec3;
using skynet::Blast;
using skynet::Damage;
using skynet::DamageKind;
using skynet::DamageTargets;
using skynet::Damageable;
using skynet::weapons::AmmoFamily;
using skynet::weapons::AmmoRecord;
using skynet::weapons::BlastCloud;
using skynet::weapons::BulletPuff;
using skynet::weapons::Effect;
using skynet::weapons::FireResult;
using skynet::weapons::ImpactPieces;
using skynet::weapons::Inventory;
using skynet::weapons::InventoryState;
using skynet::weapons::WeaponMount;
using skynet::weapons::PieceType;
using skynet::weapons::PoolRecord;
using skynet::weapons::Projectile;
using skynet::weapons::ViewModelAnimation;
using skynet::weapons::ViewModelLayout;
using skynet::weapons::ViewModelPose;
using skynet::weapons::ViewModelState;
using skynet::weapons::Shooter;
using skynet::weapons::ShotReport;
using skynet::weapons::WeaponInput;
using skynet::weapons::WeaponRecord;
using skynet::weapons::WeaponSystem;
using skynet::weapons::WeaponTable;

namespace {

bool near(float expected, float actual, float tolerance = 1e-5f) {
    return std::fabs(expected - actual) <= tolerance;
}

// ---- damage --------------------------------------------------------------

class Target : public Damageable {
public:
    explicit Target(Vec3 centre, float radius = 1.0f)
        : centre_(centre), radius_(radius) {}

    Vec3 centre() const override { return centre_; }
    float radius() const override { return radius_; }
    bool alive() const override { return alive_; }
    void take_damage(const Damage& damage) override {
        ++hits;
        last = damage;
    }

    Vec3 centre_;
    float radius_;
    bool alive_ = true;
    int hits = 0;
    Damage last;
};

void blast_test() {
    CHECK(near(500.0f, Blast::radius(600.0f)));
    CHECK(near(5.0f, Blast::radius(3.0f)));
    CHECK(near(100.0f, Blast::radius(100.0f)));

    CHECK(near(140.0f, Blast::damage(100.0f, 0.0f)));
    CHECK(near(80.0f, Blast::damage(100.0f, 60.0f)));
    // 100 * (100 - 91 + 40) / 100 = 49, below half the strength.
    CHECK(near(0.0f, Blast::damage(100.0f, 91.0f)));
    CHECK(near(5.0f, Blast::damage(10.0f, 45.0f)));

    CHECK(near(90.0f, Blast::reach(100.0f)));
    CHECK(near(42.5f, Blast::reach(3.0f)));
}

void ray_sphere_test() {
    float distance = -1.0f;
    CHECK(DamageTargets::ray_sphere(Vec3{0.0f, 0.0f, -10.0f},
                                    Vec3{0.0f, 0.0f, 1.0f}, Vec3{}, 1.0f,
                                    distance));
    CHECK(near(9.0f, distance));

    // Starting inside.
    CHECK(DamageTargets::ray_sphere(Vec3{}, Vec3{0.0f, 0.0f, 1.0f}, Vec3{},
                                    1.0f, distance));
    CHECK(near(0.0f, distance));

    // Pointing away.
    CHECK(!DamageTargets::ray_sphere(Vec3{0.0f, 0.0f, -10.0f},
                                     Vec3{0.0f, 0.0f, -1.0f}, Vec3{}, 1.0f,
                                     distance));

    // Missing.
    CHECK(!DamageTargets::ray_sphere(Vec3{0.0f, 0.0f, -10.0f},
                                     Vec3{0.0f, 0.0f, 1.0f},
                                     Vec3{5.0f, 0.0f, 0.0f}, 1.0f, distance));
}

void damage_targets_test() {
    Target a{Vec3{0.0f, 0.0f, 5.0f}};
    Target b{Vec3{0.0f, 0.0f, 3.0f}};
    DamageTargets targets;
    targets.register_owner(7, &a);
    targets.add(&a);
    targets.add(&b);
    targets.add(&a);  // no duplicate

    CHECK_EQ(3, targets.count());
    CHECK_EQ(static_cast<std::size_t>(2), targets.all().size());
    CHECK(targets.by_owner(7) == &a);
    CHECK(targets.by_owner(8) == nullptr);
    CHECK_EQ(7, targets.owner_of(&a));
    CHECK_EQ(-1, targets.owner_of(&b));

    float distance = -1.0f;
    Damageable* nearest = targets.ray_spheres(
        Vec3{}, Vec3{0.0f, 0.0f, 1.0f}, 10.0f, distance);
    CHECK(nearest == &b);
    CHECK(near(2.0f, distance));

    nearest = targets.ray_spheres(Vec3{}, Vec3{0.0f, 0.0f, 1.0f}, 10.0f,
                                  distance, &b);
    CHECK(nearest == &a);
    CHECK(near(4.0f, distance));

    // A dead target is skipped, through its owner key too.
    b.alive_ = false;
    nearest = targets.ray_spheres(Vec3{}, Vec3{0.0f, 0.0f, 1.0f}, 10.0f,
                                  distance);
    CHECK(nearest == &a);
    CHECK(near(4.0f, distance));

    a.alive_ = false;
    CHECK(targets.by_owner(7) == nullptr);

    // Radius 0 means only the collision owner can strike it.
    a.alive_ = true;
    a.radius_ = 0.0f;
    nearest = targets.ray_spheres(Vec3{}, Vec3{0.0f, 0.0f, 1.0f}, 10.0f,
                                  distance);
    CHECK(nearest == nullptr);
    CHECK(near(10.0f, distance));

    // Removal takes the target out of both lists.
    a.radius_ = 1.0f;
    targets.register_owner(9, &a);
    CHECK_EQ(7, targets.owner_of(&a));
    targets.remove(&a);
    CHECK_EQ(-1, targets.owner_of(&a));
    CHECK(targets.by_owner(9) == nullptr);
    CHECK_EQ(static_cast<std::size_t>(1), targets.all().size());

    // The damage record reaches the target whole.
    Damage hit;
    hit.points = 42.0f;
    hit.kind = DamageKind::Blast;
    hit.point = Vec3{1.0f, 2.0f, 3.0f};
    hit.scaled = true;
    b.take_damage(hit);
    CHECK_EQ(1, b.hits);
    CHECK(near(42.0f, b.last.points));
    CHECK(b.last.kind == DamageKind::Blast);
    CHECK(b.last.scaled);
    CHECK(near(1.0f, b.last.point.x));
    CHECK(near(2.0f, b.last.point.y));
    CHECK(near(3.0f, b.last.point.z));
}

// ---- weapon data ---------------------------------------------------------

WeaponRecord plain_weapon(int index) {
    return WeaponRecord(index, "W" + std::to_string(index), -1, 0, 0, 4, 0,
                        0, 0, -1, -1, 1, -1, -1, 0, 0);
}

WeaponTable test_table() {
    std::vector<WeaponRecord> weapons;
    for (int i = 0; i < 26; ++i) {
        weapons.push_back(plain_weapon(i));
    }
    weapons[1] = WeaponRecord(1, "UZI", 0, 4500, 0, 4, 0, 0, 0, -1, 0, 1,
                              -1, -1, 0, 0);
    weapons[2] = WeaponRecord(2, "SHOTGUN", 1, 4500, 0, 2, 0, 0, 0, -1, 1, 2,
                              -1, -1, 0, 0);
    weapons[15] = WeaponRecord(15, "MOLOTOV", 1, 500, 392, 1, 0, 0, 0, -1, 1,
                               1, -1, -1, 0, 0);
    weapons[19] = WeaponRecord(19, "SATCHEL", 1, 50, 0, 2, 0, 0, 0, -1, 1, 1,
                               -1, -1, 0, 0);

    std::vector<AmmoRecord> ammo;
    ammo.emplace_back(0, AmmoFamily::Hitscan, "", 0, -1, 10, 0, 0, 5, -1, 0,
                      0, 0, 0);
    ammo.emplace_back(1, AmmoFamily::Gravity, "GREN.3D", 0, 3, -50, 0, 35,
                      -1, 7, 0, 0, 0, 0);

    std::vector<PoolRecord> pools{{10, 12}, {4, 5}};
    return WeaponTable(std::move(weapons), std::move(ammo), std::move(pools),
                       {0, 1}, "test");
}

void ammo_record_test() {
    AmmoRecord rocket(1, AmmoFamily::Gravity, "GREN.3D", -1, 3, -50, 7, 120,
                      4, 5, 0, AmmoRecord::flag_bounce | AmmoRecord::flag_homing,
                      6, 2);
    CHECK(rocket.blasts());
    CHECK(near(50.0f, rocket.strength()));
    CHECK(near(120.0f / 35.0f, rocket.life()));
    CHECK(rocket.bounces());
    CHECK(!rocket.follow_camera());
    CHECK(!rocket.is_melee());

    AmmoRecord pipe_ammo(0, AmmoFamily::Hitscan, "", 0, -1, 20, 0, 0, 0, 0,
                         12, AmmoRecord::flag_follow_camera, 0, 0);
    CHECK(!pipe_ammo.blasts());
    CHECK(near(20.0f, pipe_ammo.strength()));
    CHECK(pipe_ammo.is_melee());
    CHECK(pipe_ammo.follow_camera());
    CHECK(!pipe_ammo.bounces());
}

void weapon_record_test() {
    WeaponRecord laser(7, "LASER RIFLE", 3, 1800, 0, 4, 1, 2, 20, -1, 2, 1,
                       -1, -1, WeaponRecord::flag_aimed, 0);
    CHECK(laser.aimed());
    // Rate 4: 9 DOS frames at 35 fps (FireRateTests).
    CHECK(near(9.0f / 35.0f, laser.cooldown()));

    WeaponRecord no_rate(1, "UZI", 0, 4500, 0, 0, 0, 0, 0, -1, 0, 1, -1, -1,
                         0, 0);
    CHECK(near(1.0f, no_rate.cooldown()));
    CHECK(!no_rate.aimed());
}

void weapon_table_test() {
    const WeaponTable table = test_table();

    CHECK(table.ammo_of(table.weapons[1]) == &table.ammo[0]);
    CHECK(table.ammo_of(table.weapons[2]) == &table.ammo[1]);
    CHECK(table.ammo_of(table.weapons[3]) == nullptr);

    // The weapon's own fire sound wins; -1 falls back to the ammo type's.
    CHECK_EQ(5, table.fire_sound_of(table.weapons[1]));
    CHECK_EQ(-1, table.fire_sound_of(table.weapons[2]));
    CHECK_EQ(-1, table.fire_sound_of(table.weapons[3]));

    WeaponTable own_sound = table;
    own_sound.weapons[2].fire_sound = 9;
    CHECK_EQ(9, own_sound.fire_sound_of(own_sound.weapons[2]));

    const WeaponTable future = table.with_start_list({14, 15, 19});
    CHECK(future.start_list == std::vector<int>({14, 15, 19}));
    CHECK_EQ(std::string("test"), future.source);
    CHECK_EQ(table.weapons.size(), future.weapons.size());
}

void shipped_table_test() {
    const WeaponTable shipped = WeaponTable::shipped();
    CHECK_EQ(WeaponTable::weapon_count,
             static_cast<int>(shipped.weapons.size()));
    CHECK_EQ(WeaponTable::ammo_count, static_cast<int>(shipped.ammo.size()));
    CHECK_EQ(WeaponTable::pool_count, static_cast<int>(shipped.pools.size()));
    CHECK(!shipped.source.empty());

    CHECK_EQ(std::string("PIPE"), shipped.weapons[0].name);
    CHECK_EQ(std::string("UZI"), shipped.weapons[1].name);
    CHECK_EQ(std::string("JEEP ROCKETS"), shipped.weapons[25].name);
    for (int i = 0; i < WeaponTable::weapon_count; ++i) {
        CHECK_EQ(std::string(WeaponTable::names()[static_cast<std::size_t>(i)]),
                 shipped.weapons[static_cast<std::size_t>(i)].name);
        CHECK_EQ(i, shipped.weapons[static_cast<std::size_t>(i)].index);
    }

    // SkyNET's kit also owns the motion detector (v1.00's start list).
    const auto starts = skynet::data::GameTables::start_lists();
    std::vector<int> sky_net = starts->sky_net;
    sky_net.push_back(WeaponTable::motion_detector);
    CHECK(shipped.start_list == sky_net);
    CHECK(WeaponTable::for_game(skynet::formats::GameKind::FutureShock)
              .start_list == starts->future_shock);

    // The ammo mapping: the family name, the sprite (a model pointer becomes
    // -1) and the impact bank (effect >> 7).
    const auto rows = skynet::data::GameTables::ammo();
    CHECK_EQ(rows->size(), shipped.ammo.size());
    for (std::size_t i = 0; i < rows->size() && i < shipped.ammo.size(); ++i) {
        const skynet::data::AmmoRow& row = (*rows)[i];
        const AmmoRecord& ammo = shipped.ammo[i];
        CHECK_EQ(row.index, ammo.index);
        if (row.family == "gravity") {
            CHECK(ammo.family == AmmoFamily::Gravity);
        } else if (row.family == "bolt") {
            CHECK(ammo.family == AmmoFamily::Bolt);
        } else {
            CHECK(ammo.family == AmmoFamily::Hitscan);
        }
        CHECK_EQ(row.look > 0x10000 && row.look < 0x40000 ? -1 : row.look,
                 ammo.sprite);
        CHECK_EQ(row.effect > 0 ? row.effect >> 7 : -1, ammo.impact_bank);
        CHECK_EQ(row.damage, ammo.damage);
        CHECK_EQ(row.reach, ammo.reach);
    }
}

// ---- inventory -----------------------------------------------------------

InventoryState state_of(const Inventory& inventory) {
    return inventory.save();
}

void inventory_start_test() {
    const Inventory inventory(test_table());
    CHECK(inventory.owns(0));
    CHECK(inventory.owns(1));
    CHECK(!inventory.owns(2));
    CHECK_EQ(Inventory::default_primary, inventory.primary());
    CHECK_EQ(Inventory::default_thrown, inventory.thrown());
    CHECK_EQ(10, inventory.pool(0));
    CHECK_EQ(4, inventory.pool(1));
    CHECK_EQ(0, inventory.pool(2));
    CHECK_EQ(0, inventory.pool(-1));
    CHECK(near(0.0f, inventory.fire_cooldown()));
    CHECK(near(0.0f, inventory.throw_cooldown()));
    CHECK_EQ(10, inventory.ammo_for(1));
    CHECK_EQ(4, inventory.ammo_for(15));
    CHECK_EQ(-1, inventory.ammo_for(0));
}

void inventory_ammo_test() {
    Inventory inventory(test_table());
    // Capped at the pool's max.
    CHECK_EQ(2, inventory.add_ammo(0, 5));
    CHECK_EQ(12, inventory.pool(0));
    CHECK_EQ(1, inventory.add_ammo(1, 5));
    CHECK_EQ(5, inventory.pool(1));
    CHECK_EQ(0, inventory.add_ammo(0, 100));
    CHECK_EQ(-12, inventory.add_ammo(0, -100));
    CHECK_EQ(0, inventory.pool(0));
    CHECK_EQ(0, inventory.add_ammo(5, 10));
}

void inventory_select_test() {
    Inventory inventory(test_table());
    CHECK(!inventory.select(2));  // not owned
    CHECK(!inventory.select(1));  // already held
    CHECK_EQ(1, inventory.primary());

    inventory.grant(2);
    CHECK(inventory.owns(2));
    CHECK(inventory.select(2));
    CHECK_EQ(2, inventory.primary());
    // Each gun keeps its own cooldown: a switch adds none (0x1259c6).
    CHECK(near(0.0f, inventory.fire_cooldown()));
    CHECK(!inventory.select(2));

    // Cycling walks the owned ring: 2 -> 0 -> 1 -> 2, a switch at most
    // every switch_lock.
    CHECK(!inventory.cycle(1));
    inventory.tick(Inventory::switch_lock);
    CHECK(inventory.cycle(1));
    CHECK_EQ(0, inventory.primary());
    inventory.tick(Inventory::switch_lock);
    CHECK(inventory.cycle(1));
    CHECK_EQ(1, inventory.primary());
    inventory.tick(Inventory::switch_lock);
    CHECK(inventory.cycle(-1));
    CHECK_EQ(0, inventory.primary());

    // The motion detector joins the ring as record 13 while owned.
    inventory.grant(WeaponTable::motion_detector);
    inventory.tick(Inventory::switch_lock);
    CHECK(inventory.cycle(-1));
    CHECK_EQ(WeaponTable::motion_detector, inventory.primary());
    inventory.tick(Inventory::switch_lock);
    CHECK(inventory.cycle(1));
    CHECK_EQ(0, inventory.primary());
}

void inventory_fire_test() {
    Inventory inventory(test_table());
    CHECK_EQ(1, inventory.primary());

    CHECK(inventory.try_fire(1) == FireResult::Fired);
    CHECK_EQ(9, inventory.pool(0));
    CHECK(near(9.0f / 35.0f, inventory.fire_cooldown()));
    CHECK(inventory.try_fire(1) == FireResult::Cooling);
    inventory.tick(9.0f / 35.0f);
    CHECK(near(0.0f, inventory.fire_cooldown()));

    // An empty pool clicks dry at the gun's own rate (0x1261b1).
    inventory.add_ammo(0, -100);
    CHECK_EQ(0, inventory.pool(0));
    CHECK(inventory.try_fire(1) == FireResult::Dry);
    CHECK(near(9.0f / 35.0f, inventory.fire_cooldown()));
    inventory.tick(1.0f);
    CHECK(!inventory.owns(3));
    CHECK(inventory.try_fire(3) == FireResult::NotOwned);
}

void inventory_throw_test() {
    Inventory inventory(test_table());
    CHECK_EQ(15, inventory.thrown());

    // The throw arms its cooldown even when it fails.
    CHECK(inventory.try_throw() == FireResult::Fired);
    CHECK_EQ(3, inventory.pool(1));
    // Rate 1: 36 DOS frames.
    CHECK(near(36.0f / 35.0f, inventory.throw_cooldown()));
    CHECK(inventory.try_throw() == FireResult::Cooling);
    inventory.tick(36.0f / 35.0f);
    CHECK(near(0.0f, inventory.throw_cooldown()));

    inventory.add_ammo(1, -100);
    CHECK_EQ(0, inventory.pool(1));
    CHECK(inventory.try_throw() == FireResult::Empty);
    CHECK(near(36.0f / 35.0f, inventory.throw_cooldown()));

    // Selection: only records 14-19, owned, and not the one held.
    CHECK(!inventory.select_thrown(14));
    inventory.grant(14);
    CHECK(inventory.select_thrown(14));
    CHECK_EQ(14, inventory.thrown());
    CHECK(!inventory.select_thrown(14));
    CHECK(!inventory.select_thrown(13));
    inventory.grant(13);
    CHECK(!inventory.select_thrown(13));
    CHECK(!inventory.select_thrown(20));
}

void inventory_take_test() {
    Inventory inventory(test_table());
    // Taking the held gun brings the next owned record into the hand.
    CHECK_EQ(1, inventory.primary());
    inventory.take(1);
    CHECK(!inventory.owns(1));
    CHECK_EQ(0, inventory.primary());

    // Not owned: nothing changes.
    inventory.take(5);
    CHECK(!inventory.owns(5));

    // When nothing else is owned, an unowned default falls back to record 0.
    inventory.take(0);
    CHECK(!inventory.owns(0));
    CHECK_EQ(0, inventory.primary());
}

void inventory_save_test() {
    Inventory inventory(test_table());
    inventory.grant(2);
    inventory.select(2);
    inventory.add_ammo(0, 1);
    inventory.grant(19);
    CHECK(inventory.select_thrown(19));
    const InventoryState saved = state_of(inventory);
    CHECK_EQ(saved.owned.size(), static_cast<std::size_t>(26));
    CHECK(saved.owned[2]);
    CHECK_EQ(2, saved.primary);
    CHECK_EQ(19, saved.thrown);
    CHECK_EQ(11, saved.pools[0]);

    inventory.reset();
    CHECK(!inventory.owns(2));
    CHECK_EQ(1, inventory.primary());
    CHECK_EQ(15, inventory.thrown());
    CHECK_EQ(10, inventory.pool(0));

    inventory.restore(saved);
    CHECK(inventory.owns(2));
    CHECK_EQ(2, inventory.primary());
    CHECK_EQ(19, inventory.thrown());
    CHECK_EQ(11, inventory.pool(0));
    CHECK(near(0.0f, inventory.fire_cooldown()));

    // A short state only writes the records and pools it has.
    InventoryState partial;
    partial.owned = {false};
    partial.pools = {3};
    partial.primary = 5;
    partial.thrown = 16;
    inventory.restore(partial);
    CHECK(!inventory.owns(0));
    CHECK(inventory.owns(2));  // untouched past the state's length
    CHECK_EQ(3, inventory.pool(0));
    CHECK_EQ(4, inventory.pool(1));  // untouched
    CHECK_EQ(5, inventory.primary());
    CHECK_EQ(16, inventory.thrown());
}

// ---- projectile ----------------------------------------------------------

void projectile_bounce_test() {
    Vec3 bounced;
    CHECK_EQ(Projectile::BounceOutcome::Bounce,
             Projectile::bounce(Vec3{300.0f, -30.0f, 0.0f},
                                Vec3{-1.0f, 0.0f, 0.0f}, bounced));
    CHECK(bounced == (Vec3{-200.0f, -20.0f, 0.0f}));

    // 60 u/s bounced to 40: under the dead speed.
    CHECK_EQ(Projectile::BounceOutcome::Detonate,
             Projectile::bounce(Vec3{60.0f, 0.0f, 0.0f},
                                Vec3{-1.0f, 0.0f, 0.0f}, bounced));
    // On a floor, at most 100 u/s bounces no more (140 -> 93).
    CHECK_EQ(Projectile::BounceOutcome::Detonate,
             Projectile::bounce(Vec3{0.0f, -140.0f, 0.0f},
                                Vec3{0.0f, 1.0f, 0.0f}, bounced));
    // The same speed off a wall still bounces.
    CHECK_EQ(Projectile::BounceOutcome::Bounce,
             Projectile::bounce(Vec3{140.0f, 0.0f, 0.0f},
                                Vec3{-1.0f, 0.0f, 0.0f}, bounced));
    // A floor's up threshold is 252/256: a steep slope is not a floor.
    Vec3 shallow;
    const Vec3 down_normal = Vec3{0.0f, 1.0f, 0.2f}.normalized();
    CHECK_EQ(Projectile::BounceOutcome::Bounce,
             Projectile::bounce(Vec3{0.0f, -140.0f, 0.0f}, down_normal, shallow));
}

void projectile_lobbed_test() {
    WeaponRecord weapon;
    AmmoRecord ammo;
    ammo.family = AmmoFamily::Gravity;
    Projectile shot(weapon, ammo);
    CHECK(shot.lobbed());
    CHECK(!shot.done);
    CHECK(!shot.harmless);
    CHECK_EQ(0, shot.bounces);
    CHECK(shot.source == nullptr);

    ammo.family = AmmoFamily::Bolt;
    Projectile bolt(weapon, ammo);
    CHECK(!bolt.lobbed());
}

void effect_test() {
    Effect effect;
    CHECK_EQ(0, effect.frame());
    effect.animated = true;
    effect.age = 0.1f;
    CHECK_EQ(2, effect.frame());  // 24 fps
    effect.life = 0.5f;
    CHECK(!effect.done());
    effect.age = 0.5f;
    CHECK(effect.done());
    CHECK_EQ(12, effect.frame());
}

// ---- impact pieces -------------------------------------------------------

retroeng::physics::TriangleGrid floor_grid(float y) {
    using retroeng::physics::Triangle;
    constexpr float half = 100000.0f;
    std::vector<Triangle> triangles;
    triangles.push_back(Triangle{{-half, y, -half}, {half, y, -half},
                                 {half, y, half}, -1});
    triangles.push_back(Triangle{{-half, y, -half}, {half, y, half},
                                 {-half, y, half}, -1});
    return retroeng::physics::TriangleGrid(std::move(triangles));
}

void piece_types_test() {
    CHECK_EQ(static_cast<std::size_t>(5), ImpactPieces::types().size());
    const PieceType expected[] = {
        {1, (192 << 7) | 1, 105, 200, 70000, 0x1CC},
        {2, (192 << 7) | 0, 35, 125, 50000, 0x14C},
        {3, (192 << 7) | 2, 60, 175, 90000, 0x14C},
        {4, (192 << 7) | 0, 105, 200, 50000, 0x14C},
        {5, (192 << 7) | 2, 35, -400, 30000, 0x148},
    };
    for (std::size_t i = 0; i < ImpactPieces::types().size(); ++i) {
        CHECK(ImpactPieces::types()[i] == expected[i]);
    }
    CHECK(ImpactPieces::type_of(1) != nullptr);
    CHECK(near(1.5f, ImpactPieces::type_of(1)->life()));  // 105 / 70
    CHECK(ImpactPieces::type_of(1)->falls());
    CHECK(ImpactPieces::type_of(1)->timed());
    CHECK(ImpactPieces::type_of(1)->animated());
    CHECK(ImpactPieces::type_of(1)->loops());
    CHECK(ImpactPieces::type_of(1)->drawn());
    CHECK(ImpactPieces::type_of(5)->speed < 0);
    CHECK(ImpactPieces::type_of(99) == nullptr);
}

void pieces_burst_settle_and_expire_test() {
    retroeng::physics::CollisionWorld world;
    retroeng::physics::TriangleGrid floor = floor_grid(0.0f);
    world.add(floor);

    constexpr float dt = 1.0f / 60.0f;
    ImpactPieces pieces;
    const PieceType& type = *ImpactPieces::type_of(1);
    // A shell falling on the floor: the pieces leave up off it.
    CHECK_EQ(15, pieces.spawn(15, 1, Vec3{0.0f, 2.0f, 0.0f},
                              Vec3{0.3f, -1.0f, 0.0f}, Vec3{0.0f, 1.0f, 0.0f}));
    CHECK_EQ(15, pieces.active_count());
    for (int i = 0; i < pieces.high(); ++i) {
        const ImpactPieces::Piece& piece = pieces.slots()[i];
        CHECK(piece.velocity.y > 0.0f);
        CHECK(near(200.0f, piece.velocity.length(), 1.0f));
    }

    float max_y = 0.0f;
    for (float time = 0.0f; time < type.life() * 0.9f; time += dt) {
        pieces.step(dt, &world);
        for (int i = 0; i < pieces.high(); ++i) {
            const ImpactPieces::Piece& piece = pieces.slots()[i];
            max_y = std::max(max_y, piece.position.y);
            CHECK(piece.position.y >= -0.01f);
        }
    }

    CHECK(max_y > 20.0f);
    CHECK_EQ(15, pieces.active_count());
    for (int i = 0; i < pieces.high(); ++i) {
        const ImpactPieces::Piece& piece = pieces.slots()[i];
        CHECK(piece.resting);
        CHECK(near(1.0f, piece.position.y, 0.1f));  // on the floor, one up
    }

    for (float time = 0.0f; time < type.life() * 0.2f; time += dt) {
        pieces.step(dt, &world);
    }
    CHECK_EQ(0, pieces.active_count());
    CHECK_EQ(0, pieces.high());
}

void pieces_pool_limit_test() {
    constexpr float dt = 1.0f / 60.0f;
    ImpactPieces pieces;
    CHECK_EQ(ImpactPieces::capacity,
             pieces.spawn(1000, 2, Vec3{}, Vec3{0.0f, -1.0f, 0.0f},
                          Vec3{0.0f, 1.0f, 0.0f}));
    CHECK_EQ(0, pieces.spawn(1, 2, Vec3{}, Vec3{0.0f, -1.0f, 0.0f},
                             Vec3{0.0f, 1.0f, 0.0f}));
    for (float time = 0.0f; time < 1.0f; time += dt) {
        pieces.step(dt, nullptr);  // no world: as DOS, they fall through
    }
    CHECK_EQ(0, pieces.active_count());

    // Freed slots are reused.
    CHECK_EQ(16, pieces.spawn(16, 3, Vec3{}, Vec3{0.0f, -1.0f, 0.0f},
                              Vec3{0.0f, 1.0f, 0.0f}));
    CHECK_EQ(0, pieces.spawn(1, 99, Vec3{}, Vec3{0.0f, -1.0f, 0.0f},
                             Vec3{0.0f, 1.0f, 0.0f}));
    pieces.clear();
    CHECK_EQ(0, pieces.high());
}

void piece_frames_test() {
    ImpactPieces::Piece once;
    once.flags = 0x14C;
    once.life = 1.0f;
    once.age = 0.99f;
    CHECK_EQ(3, ImpactPieces::frame_of(once, 4));
    once.age = 0.0f;
    CHECK_EQ(0, ImpactPieces::frame_of(once, 4));

    ImpactPieces::Piece loop;
    loop.flags = 0x1CC;
    loop.life = 1.5f;
    loop.phase = 2;
    loop.age = 1.0f / 12.0f;  // one frame at 12 a second
    CHECK_EQ(3, ImpactPieces::frame_of(loop, 4));

    // A still sprite always shows frame 0.
    ImpactPieces::Piece still;
    still.flags = 0x04;
    still.age = 5.0f;
    CHECK_EQ(0, ImpactPieces::frame_of(still, 4));
}

void view_model_frame_length_test() {
    // UZI: rate 5, four frames; the pipe's swing; the rocket launcher: capped;
    // one frame: no animation.
    CHECK(near(0.05f, ViewModelAnimation::frame_seconds(0.2f, 4), 1e-5f));
    CHECK(near(0.5f / 7.0f, ViewModelAnimation::frame_seconds(0.5f, 7), 1e-5f));
    CHECK(near(0.125f, ViewModelAnimation::frame_seconds(1.0f, 5), 1e-5f));
    CHECK(near(0.0f, ViewModelAnimation::frame_seconds(1.0f, 1), 1e-5f));
}

void view_model_switch_gun_test() {
    ViewModelAnimation a;
    a.tick(0.0f, 0, 7, 0.5f);
    a.fire();
    a.tick(0.1f, 0, 7, 0.5f);
    CHECK(a.firing());
    CHECK(a.frame() != 0);
    a.tick(0.01f, 1, 4, 0.2f);
    CHECK(!a.firing());
    CHECK_EQ(0, a.frame());
}

void view_model_throw_test() {
    ViewModelAnimation a;
    a.throw_item();
    a.tick(ViewModelAnimation::throw_seconds / 2.0f, 1, 4, 0.2f);
    CHECK(near(1.0f, a.throw_dip(), 1e-3f));
    a.tick(ViewModelAnimation::throw_seconds, 1, 4, 0.2f);
    CHECK(near(0.0f, a.throw_dip(), 1e-5f));
}

void view_model_state_test() {
    CHECK(ViewModelState{1}.visible());
    CHECK((!ViewModelState{1, false}.visible()));
    CHECK((!ViewModelState{1, true, true}.visible()));
    CHECK((!ViewModelState{1, true, false, true}.visible()));
    CHECK(!ViewModelState{-1}.visible());
    CHECK(!ViewModelLayout::cfa_name(20).has_value());
    CHECK(!ViewModelLayout::cfa_name(15).has_value());
    CHECK_EQ(std::string("WEAPON06.CFA"), *ViewModelLayout::cfa_name(6));
}

void view_model_pose_test() {
    const ViewModelPose rest;
    CHECK_EQ(-1, rest.record);
    CHECK_EQ(0, rest.frame);
    CHECK(near(0.0f, rest.throw_dip, 1e-6f));
    CHECK(rest == ViewModelPose{});
    CHECK(!(rest != ViewModelPose{}));

    ViewModelPose shot;
    shot.record = 4;
    shot.frame = 2;
    shot.throw_dip = 0.5f;
    CHECK(shot == (ViewModelPose{4, 2, 0.5f}));
    CHECK(shot != rest);
    shot.throw_dip = 0.0f;
    CHECK(shot != (ViewModelPose{4, 2, 0.5f}));
}

void view_model_layout_test() {
    const int sizes[][2] = {{1269, 700}, {1920, 1080}, {1024, 768}, {2560, 1080}};
    for (const auto& size : sizes) {
        const int w = size[0], h = size[1];
        const float s = ViewModelLayout::scale(w, h);
        const int panel = skynet::hud::panel_pixels(w, h);
        CHECK(near(static_cast<float>(h - panel) / 160.0f, s, 1e-4f));

        // A frame whose left edge is DOS x 160 starts on the crosshair's
        // column.
        const retroeng::Vec2 centre =
            skynet::hud::view_centre(w, h);
        const auto r = ViewModelLayout::place(w, h, 160, 72, 87);
        CHECK_EQ(centre.x, r.x);
        CHECK(near(std::rint(72.0f * s), r.width, 1.0f));
        // Its foot sinks Overlap DOS pixels behind the panel's top edge.
        CHECK(near(static_cast<float>(h - panel) +
                       ViewModelLayout::overlap * s,
                   r.bottom(), 0.51f));
        CHECK(near(87.0f * s, r.height, 1.01f));
        // Whole pixels.
        CHECK(near(std::rint(r.x), r.x, 1e-5f));
        CHECK(near(std::rint(r.y), r.y, 1e-5f));
        // DOS's view centre (80 lines above the panel) is half the view
        // above it.
        CHECK(near(static_cast<float>(h - panel) - 80.0f * s, centre.y, 0.51f));
    }
}

void view_model_throw_lowers_test() {
    const auto rest = ViewModelLayout::place(1920, 1080, 156, 72, 87);
    const auto low = ViewModelLayout::place(1920, 1080, 156, 72, 87,
                                            skynet::hud::HudStyle::Classic,
                                            1.0f);
    CHECK_EQ(rest.x, low.x);
    CHECK(near(ViewModelLayout::throw_drop * ViewModelLayout::scale(1920, 1080),
               low.y - rest.y, 0.51f));
}

void view_model_godot_view_x_test() {
    const WeaponTable table = WeaponTable::shipped();
    for (std::size_t r = 0; r < ViewModelLayout::godot_view_x.size(); ++r) {
        CHECK(r < table.weapons.size());
        if (r < table.weapons.size()) {
            CHECK_EQ(ViewModelLayout::godot_view_x[r],
                     table.weapons[r].view_x);
        }
    }
}

// ---- the weapon system ---------------------------------------------------

/// Bullets fly (0x1261b1): `ticks` ticks of 1/60 s with the triggers off.
void fly(WeaponSystem& weapons, const Shooter& s, int ticks = 8) {
    for (int i = 0; i < ticks; ++i) {
        weapons.tick(WeaponInput{}, s, 1.0f / 60.0f);
    }
}

WeaponTable weapon_system_table() {
    std::vector<WeaponRecord> weapons;
    for (int i = 0; i < 26; ++i) {
        weapons.push_back(plain_weapon(i));
    }

    // The pipe: a blow of reach 120 flying at 500 (0x123282).
    weapons[0] = WeaponRecord(0, "PIPE", 2, 500, 0, 4, 0, 0, 0, -1, -1, 0, -1,
                              -1, 0, 0);
    // A hitscan gun that fires from the eye.
    weapons[1] = WeaponRecord(1, "UZI", 0, 4500, 0, 4, 0, 0, 0, -1, 0, 1,
                              -1, -1, 0, 0);
    // A hitscan gun with a muzzle offset.
    weapons[2] = WeaponRecord(2, "SHOTGUN", 0, 4500, 0, 2, 5, 10, 40, -1, 0,
                              1, -1, -1, 0, 0);
    // A bolt rocket with a blast, fired from x 5 (a mirrored barrel is -5).
    weapons[3] = WeaponRecord(3, "ROCKET", 3, 1200, 0, 2, 5, 0, 0, -1, 0, 1,
                              -1, -1, 0, 0);
    // A thrown, bouncing gravity body.
    weapons[15] = WeaponRecord(15, "MOLOTOV", 1, 500, 392, 1, 0, 0, 0, -1, 1,
                               1, -1, -1, 0, 0);

    std::vector<AmmoRecord> ammo;
    ammo.emplace_back(0, AmmoFamily::Hitscan, "", 0, 3, 10, 0, 0, 5, -1, 0, 0,
                      0, 0);
    ammo.emplace_back(1, AmmoFamily::Gravity, "GREN.3D", 0, 3, -50, 0, 35, -1,
                      -1, 0, AmmoRecord::flag_bounce, 0, 0);
    ammo.emplace_back(2, AmmoFamily::Hitscan, "", 0, -1, 20, 0, 0, 0, 7, 120,
                      0, 0, 0);
    ammo.emplace_back(3, AmmoFamily::Bolt, "ROCK.3D", 0, 3, -50, 120, 120, 4,
                      5, 0, AmmoRecord::flag_follow_camera, 2, 1);

    std::vector<PoolRecord> pools{{10, 20}, {4, 5}};
    return WeaponTable(std::move(weapons), std::move(ammo), std::move(pools),
                       {0, 1, 2, 3, 15}, "test");
}

retroeng::physics::TriangleGrid wall_grid(float z) {
    using retroeng::physics::Triangle;
    std::vector<Triangle> triangles;
    triangles.push_back(Triangle{{-1e4f, -1e4f, z}, {1e4f, -1e4f, z},
                                 {1e4f, 1e4f, z}});
    triangles.push_back(Triangle{{-1e4f, -1e4f, z}, {1e4f, 1e4f, z},
                                 {-1e4f, 1e4f, z}});
    return retroeng::physics::TriangleGrid(std::move(triangles));
}

class TestMount final : public WeaponMount {
public:
    void tick(Inventory&, float) override { ++ticks; }

    std::optional<Triggered> trigger(bool secondary, Inventory&) override {
        if (secondary) {
            return std::nullopt;
        }

        return Triggered{3, true};
    }

    void fired(bool secondary, FireResult result) override {
        ++fired_count;
        fired_secondary = secondary;
        fired_result = result;
    }

    Shooter aim(const Shooter& shooter) override { return shooter; }

    int ticks = 0;
    int fired_count = 0;
    bool fired_secondary = true;
    FireResult fired_result = FireResult::NotOwned;
};

void weapon_basis_test() {
    const auto b = WeaponSystem::basis(0.0f, 0.0f);
    CHECK(near(0.0f, b.forward.x));
    CHECK(near(-1.0f, b.forward.z));
    CHECK(near(1.0f, b.right.x));
    CHECK(near(0.0f, b.right.z));
    CHECK(near(1.0f, b.up.y));

    Shooter s;
    Vec3 p = WeaponSystem::muzzle_point(s, Vec3{}, 0.0f);
    CHECK(near(0.0f, p.x));
    CHECK(near(0.0f, p.y));
    CHECK(near(-20.0f, p.z));

    p = WeaponSystem::muzzle_point(s, Vec3{15.0f, 12.0f, 40.0f}, 0.0f);
    CHECK(near(15.0f, p.x));
    CHECK(near(-12.0f, p.y));
    CHECK(near(-60.0f, p.z));

    // A muzzle leads by the distance the shooter covers along the view.
    s.velocity = Vec3{0.0f, 0.0f, -100.0f};
    p = WeaponSystem::muzzle_point(s, Vec3{}, 0.5f);
    CHECK(near(-70.0f, p.z));
    s.velocity = Vec3{0.0f, 0.0f, 100.0f};
    p = WeaponSystem::muzzle_point(s, Vec3{}, 0.5f);
    CHECK(near(-20.0f, p.z));
}

void weapon_hitscan_test() {
    const WeaponTable table = weapon_system_table();
    retroeng::physics::CollisionWorld world;
    DamageTargets targets;
    Target enemy{Vec3{0.0f, 0.0f, -500.0f}, 20.0f};
    targets.add(&enemy);

    WeaponSystem weapons(table, world, &targets);
    int fired_record = -1;
    bool fired_thrown = true;
    int shot_record = -1;
    Vec3 shot_from;
    Vec3 shot_dir;
    std::vector<ShotReport> reports;
    weapons.fired = [&](int record, bool thrown) {
        fired_record = record;
        fired_thrown = thrown;
    };
    weapons.shot = [&](int record, const Vec3& from, const Vec3& dir) {
        shot_record = record;
        shot_from = from;
        shot_dir = dir;
    };
    weapons.reported = [&](const ShotReport& r) { reports.push_back(r); };

    const Shooter s;
    CHECK(weapons.fire(s) == FireResult::Fired);
    CHECK_EQ(0, enemy.hits);  // in flight
    fly(weapons, s);
    CHECK_EQ(1, enemy.hits);
    CHECK(near(12.5f, enemy.last.points));  // 10 x the MED 1.25
    CHECK(enemy.last.kind == DamageKind::Direct);
    CHECK(enemy.last.scaled);
    CHECK(near(-480.0f, enemy.last.point.z));
    CHECK_EQ(9, weapons.inventory().pool(0));
    CHECK(weapons.inventory().fire_cooldown() > 0.0f);

    CHECK_EQ(1, fired_record);
    CHECK(!fired_thrown);
    CHECK_EQ(1, shot_record);
    CHECK(near(0.0f, shot_from.z));  // a hitscan leaves from the eye
    CHECK(near(-1.0f, shot_dir.z));
    CHECK_EQ(static_cast<std::size_t>(1), reports.size());
    CHECK(std::string(reports[0].what) == "hit");
    CHECK_EQ(1, reports[0].weapon);

    // The puff shows on a machine too (DOS FUN_0012311f: on anything but the
    // soldier), with the impact bank's effect beside it (1.1.0 #8).
    CHECK_EQ(static_cast<std::size_t>(1), weapons.puffs().size());
    REQUIRE(!weapons.effects().empty());
    CHECK(weapons.effects().back().kind ==
          skynet::weapons::EffectKind::Impact);
    CHECK(near(12.5f, reports[0].points));
    CHECK(reports[0].target == &enemy);

    // The cooldown holds the next pull.
    CHECK(weapons.fire(s) == FireResult::Cooling);
    weapons.tick(WeaponInput{}, s, 9.0f / 35.0f);
    CHECK(weapons.fire(s) == FireResult::Fired);
    fly(weapons, s);
    CHECK_EQ(2, enemy.hits);
    CHECK_EQ(8, weapons.inventory().pool(0));

    // Not owned: the swapped-out record cannot fire.
    CHECK(weapons.fire_record(5, s) == FireResult::NotOwned);
    CHECK(weapons.fire_record(99, s) == FireResult::NotOwned);
}

void weapon_wall_test() {
    const WeaponTable table = weapon_system_table();
    retroeng::physics::CollisionWorld world;
    retroeng::physics::TriangleGrid wall = wall_grid(-400.0f);
    world.add(wall);
    DamageTargets targets;

    WeaponSystem weapons(table, world, &targets);
    std::vector<ShotReport> reports;
    weapons.reported = [&](const ShotReport& r) { reports.push_back(r); };

    const Shooter s;
    CHECK(weapons.fire(s) == FireResult::Fired);
    fly(weapons, s);
    REQUIRE_EQ(static_cast<std::size_t>(1), reports.size());
    CHECK(std::string(reports[0].what) == "wall");
    CHECK_EQ(-1, reports[0].owner);

    CHECK_EQ(static_cast<std::size_t>(1), weapons.puffs().size());
    const BulletPuff& puff = weapons.puffs()[0];
    CHECK(near(1.0f, puff.normal.z));
    CHECK(near(-398.0f, puff.at.z));  // two off the surface
    CHECK(near(-1.0f, puff.incoming.z));
    CHECK(!puff.metal);
    CHECK(near(0.8f, puff.scale));  // sqrt(10/20), clamped up

    // The impact bank's animation keeps the shot's ammo, and its size is
    // capped by the distance. (The muzzle flash is gone by now.)
    REQUIRE_EQ(static_cast<std::size_t>(1), weapons.effects().size());
    const Effect& effect = weapons.effects()[0];
    CHECK_EQ(3, effect.bank);
    CHECK(effect.animated);
    CHECK(effect.kind == skynet::weapons::EffectKind::Impact);
    CHECK(effect.ammo == nullptr);  // a wall hit has no shot's light
    CHECK(near(120.0f, effect.size));
    CHECK(near(8.0f / Effect::fps, effect.life));

    // A metal map throws sparks with the dust.
    weapons.metal_world = true;
    weapons.tick(WeaponInput{}, s, 9.0f / 35.0f);
    CHECK(weapons.fire(s) == FireResult::Fired);
    fly(weapons, s);
    CHECK_EQ(static_cast<std::size_t>(2), weapons.puffs().size());
    CHECK(weapons.puffs()[1].metal);
}

void weapon_own_flash_test() {
    // The own flash's light sits just ahead of the gun, out of the wall in
    // front of it: 70 units down the shot it lit things from inside (#80).
    const WeaponTable table = weapon_system_table();
    constexpr float near_wall = -50.0f;
    constexpr float ahead_max = 20.0f;
    for (const bool walled : {false, true}) {
        retroeng::physics::CollisionWorld world;
        retroeng::physics::TriangleGrid wall = wall_grid(near_wall);
        if (walled) {
            world.add(wall);
        }
        DamageTargets targets;
        WeaponSystem weapons(table, world, &targets);
        const Shooter s;
        CHECK(weapons.fire(s) == FireResult::Fired);
        REQUIRE(!weapons.effects().empty());
        const Effect& flash = weapons.effects()[0];
        CHECK(flash.kind == skynet::weapons::EffectKind::OwnFlash);
        const float gun =
            (WeaponSystem::flash_at_gun +
             retroeng::Vec3{0.0f, 0.0f, WeaponSystem::muzzle_ahead})
                .length();
        CHECK(retroeng::distance(flash.position, s.eye) <= gun + ahead_max);
        if (walled) {
            CHECK(flash.position.z > near_wall);
        }
    }
}

void weapon_melee_test() {
    const WeaponTable table = weapon_system_table();
    retroeng::physics::CollisionWorld world;
    DamageTargets targets;
    Target enemy{Vec3{0.0f, 0.0f, -100.0f}, 10.0f};
    targets.add(&enemy);

    WeaponSystem weapons(table, world, &targets);
    std::vector<ShotReport> reports;
    weapons.reported = [&](const ShotReport& r) { reports.push_back(r); };

    const Shooter s;
    CHECK(weapons.inventory().select(0));
    weapons.tick(WeaponInput{}, s, Inventory::switch_lock);
    CHECK(weapons.fire(s) == FireResult::Fired);
    CHECK_EQ(0, enemy.hits);  // the blow flies at 500
    fly(weapons, s, 15);
    CHECK_EQ(1, enemy.hits);
    CHECK(near(25.0f, enemy.last.points));  // 20 x the MED 1.25
    CHECK(enemy.last.kind == DamageKind::Melee);
    CHECK_EQ(static_cast<std::size_t>(1), reports.size());
    CHECK(std::string(reports[0].what) == "melee");

    // A swing at nothing reports where it stopped.
    WeaponSystem empty(table, world);
    reports.clear();
    empty.reported = [&](const ShotReport& r) { reports.push_back(r); };
    CHECK(empty.inventory().select(0));
    empty.tick(WeaponInput{}, s, Inventory::switch_lock);
    CHECK(empty.fire(s) == FireResult::Fired);
    fly(empty, s, 20);
    REQUIRE_EQ(static_cast<std::size_t>(1), reports.size());
    CHECK(std::string(reports[0].what) == "swing");
    CHECK_EQ(0, reports[0].weapon);
    // Past 120 from its launch 20 ahead, within a tick's flight.
    CHECK(reports[0].point.z < -140.0f);
    CHECK(reports[0].point.z > -150.0f);
}

void weapon_projectile_blast_test() {
    const WeaponTable table = weapon_system_table();
    retroeng::physics::CollisionWorld world;
    DamageTargets targets;
    Target direct{Vec3{0.0f, 0.0f, -500.0f}, 20.0f};
    Target splash{Vec3{0.0f, 0.0f, -520.0f}, 10.0f};
    targets.add(&direct);
    targets.add(&splash);

    WeaponSystem weapons(table, world, &targets);
    weapons.effect_frames = [](int bank) { return bank == 3 ? 12 : 8; };
    std::vector<ShotReport> reports;
    weapons.reported = [&](const ShotReport& r) { reports.push_back(r); };

    const Shooter s;
    CHECK(weapons.fire_record(3, s) == FireResult::Fired);
    CHECK_EQ(static_cast<std::size_t>(1), weapons.projectiles().size());
    const Projectile& rocket = weapons.projectiles()[0];
    CHECK(!rocket.lobbed());
    CHECK(near(5.0f, rocket.position.x));  // the gun's muzzle
    CHECK(near(-1200.0f, rocket.velocity.z));

    // The blast sits 50 back along the flight from the entry (-430.64, issue
    // #36): the splash target 42 to its side.
    splash.centre_ = Vec3{rocket.position.x + 42.0f, rocket.position.y, -430.64f};

    // 1200 u/s: four 0.1 s ticks to the target (entry at -480.64).
    for (int i = 0; i < 4; ++i) {
        weapons.tick(WeaponInput{}, s, 0.1f);
    }

    CHECK(weapons.projectiles().empty());
    CHECK_EQ(1, direct.hits);
    CHECK(near(62.5f, direct.last.points));  // 50 x the MED 1.25
    CHECK(direct.last.kind == DamageKind::Direct);

    CHECK_EQ(static_cast<std::size_t>(1), weapons.blasts().size());
    CHECK(near(50.4f, weapons.blasts()[0].radius));  // 72 x 0.7
    const Effect& effect = weapons.effects().back();
    CHECK_EQ(3, effect.bank);
    CHECK(effect.kind == skynet::weapons::EffectKind::Explosion);
    CHECK(near(144.0f, effect.size));
    CHECK(near(12.0f / Effect::fps, effect.life));

    CHECK_EQ(static_cast<std::size_t>(1), weapons.impacts().size());
    CHECK(!weapons.impacts()[0].robot);
    CHECK_EQ(2, weapons.pieces.active_count());

    CHECK(std::string(reports[0].what) == "hit");

    // The 50-point blast reaches 65 and does not scale; it goes off 0.375 s
    // after the impact (0x12420f, 0x12433a).
    CHECK_EQ(0, splash.hits);
    weapons.tick(WeaponInput{}, s, 0.4f);
    CHECK_EQ(1, splash.hits);
    CHECK(splash.last.kind == DamageKind::Blast);
    CHECK(splash.last.points > 47.0f);
    CHECK(splash.last.points < 50.0f);
    CHECK(!splash.last.scaled);
    REQUIRE(reports.size() >= 2);
    CHECK(std::string(reports[1].what) == "blast");
}

// The laser rifle's bolt leaves from its barrel (16 right, 14 down) and flies
// at the point under the crosshair (+0x5c bit 1). DOS takes that point from
// whatever is drawn there, a robot too (0x125bef, 0x1261b1): a chest on the
// crosshair is hit, over the sky and before a far wall alike (#92).
void weapon_aimed_robot_test() {
    constexpr int laser = 7;
    constexpr float step = 1.0f / 60.0f;

    const WeaponTable table = WeaponTable::shipped();
    REQUIRE(table.weapons[laser].aimed());

    for (const bool walled : {false, true}) {
        retroeng::physics::CollisionWorld world;
        retroeng::physics::TriangleGrid wall = wall_grid(-3000.0f);
        if (walled) {
            world.add(wall);
        }

        DamageTargets targets;
        Target chest{Vec3{0.0f, 0.0f, -1000.0f}, 10.0f};
        targets.add(&chest);

        WeaponSystem weapons(table, world, &targets);
        const Shooter s;
        CHECK(weapons.fire_record(laser, s) == FireResult::Fired);
        for (float time = 0.0f; time < 1.0f; time += step) {
            weapons.tick(WeaponInput{}, s, step);
        }

        CHECK_EQ(1, chest.hits);
    }
}

void weapon_throw_test() {
    const WeaponTable table = weapon_system_table();
    retroeng::physics::CollisionWorld world;
    WeaponSystem weapons(table, world);
    int fired_record = -1;
    bool fired_thrown = false;
    weapons.fired = [&](int record, bool thrown) {
        fired_record = record;
        fired_thrown = thrown;
    };

    const Shooter s;
    CHECK_EQ(Inventory::default_thrown, weapons.inventory().thrown());
    CHECK(weapons.throw_item(s) == FireResult::Fired);
    CHECK_EQ(15, fired_record);
    CHECK(fired_thrown);
    CHECK_EQ(3, weapons.inventory().pool(1));
    CHECK(near(36.0f / 35.0f, weapons.inventory().throw_cooldown()));

    // 500 along the view tipped half up (DOS 0x1263cc), falling at the
    // record's 392.
    const float up = 500.0f / std::sqrt(1.25f) * 0.5f;
    CHECK_EQ(static_cast<std::size_t>(1), weapons.projectiles().size());
    const Projectile& body = weapons.projectiles()[0];
    CHECK(body.lobbed());
    CHECK(near(-500.0f / std::sqrt(1.25f), body.velocity.z, 1e-3f));
    CHECK(near(up, body.velocity.y, 1e-3f));
    CHECK(near(392.0f, body.fall));

    // The throw cools down on its own register.
    CHECK(weapons.throw_item(s) == FireResult::Cooling);

    // The lobbed body falls under gravity.
    weapons.tick(WeaponInput{}, s, 0.1f);
    CHECK(near(up - 392.0f * 0.1f, weapons.projectiles()[0].velocity.y, 1e-3f));
    CHECK(near((up - 39.2f) * 0.1f, weapons.projectiles()[0].position.y, 1e-3f));
}

void weapon_enemy_fire_test() {
    const WeaponTable table = weapon_system_table();
    retroeng::physics::CollisionWorld world;
    DamageTargets targets;
    Target player{Vec3{0.0f, 0.0f, -300.0f}, 10.0f};
    Target robot{Vec3{}, 1.0f};

    WeaponSystem weapons(table, world, &targets);
    weapons.player = &player;
    const AmmoRecord& hitscan = weapons.table().ammo[0];
    const AmmoRecord& bolt = weapons.table().ammo[3];
    const Shooter s;

    weapons.enemy_fire(robot, hitscan, Vec3{}, Vec3{0.0f, 0.0f, -1.0f},
                       2000.0f);
    CHECK_EQ(0, player.hits);  // a bullet flies (0x122f64)
    weapons.tick(WeaponInput{}, s, 0.2f);
    CHECK_EQ(1, player.hits);
    // The robot's shot is unscaled by the difficulty here (1.0).
    CHECK(near(10.0f, player.last.points));
    CHECK(player.last.scaled);

    weapons.enemy_fire(robot, bolt, Vec3{}, Vec3{0.0f, 0.0f, -1.0f}, 1000.0f);
    CHECK_EQ(static_cast<std::size_t>(1), weapons.projectiles().size());
    CHECK(weapons.projectiles()[0].source == &robot);
    for (int i = 0; i < 3; ++i) {
        weapons.tick(WeaponInput{}, s, 0.1f);
    }
    weapons.tick(WeaponInput{}, s, 0.4f);

    CHECK(weapons.projectiles().empty());
    // The direct hit, then its own blast 50 back along the flight (60 from
    // the soldier: 50 * (50 - 60 + 40) / 50; FUN_00124886 spares none).
    CHECK_EQ(3, player.hits);
    CHECK(near(30.0f, player.last.points));
    CHECK(player.last.kind == DamageKind::Blast);

    // The robot that fired it is passed through, not struck.
    CHECK_EQ(0, robot.hits);

    // A robot's shot on the soldier shows no puff (DOS FUN_0012311f); on a
    // machine it does (1.1.0 #8).
    CHECK(weapons.puffs().empty());
    Target victim{Vec3{400.0f, 0.0f, 0.0f}, 20.0f};
    targets.add(&victim);
    weapons.enemy_fire(robot, hitscan, Vec3{}, Vec3{1.0f, 0.0f, 0.0f},
                       2000.0f);
    weapons.tick(WeaponInput{}, s, 0.2f);
    CHECK_EQ(1, victim.hits);
    CHECK_EQ(static_cast<std::size_t>(1), weapons.puffs().size());
}

// A robot's bolt reaches as far as its gun shoots (#79): DOS ends a shot 6000
// from its launch (0x12311f), not by a clock.
void weapon_bolt_range_test() {
    constexpr int plasma = 8;
    constexpr float bolt_speed = 800.0f;
    constexpr float turret_range = 1900.0f;
    constexpr float step = 1.0f / 60.0f;

    const WeaponTable table = WeaponTable::shipped();
    retroeng::physics::CollisionWorld world;
    DamageTargets targets;
    Target player{Vec3{0.0f, 0.0f, -turret_range}, 10.0f};
    Target robot{Vec3{}, 1.0f};
    const Shooter s;

    WeaponSystem weapons(table, world, &targets);
    weapons.player = &player;
    const AmmoRecord& bolt = table.ammo[plasma];
    weapons.enemy_fire(robot, bolt, Vec3{}, Vec3{0.0f, 0.0f, -1.0f},
                       bolt_speed);
    for (float time = 0.0f; time < 3.0f; time += step) {
        weapons.tick(WeaponInput{}, s, step);
    }

    CHECK_EQ(1, player.hits);

    // Along +X nothing is in its way: it flies 6000, then runs out.
    weapons.enemy_fire(robot, bolt, Vec3{}, Vec3{1.0f, 0.0f, 0.0f},
                       bolt_speed);
    for (float flown = 0.0f; flown < 5900.0f; flown += bolt_speed * step) {
        weapons.tick(WeaponInput{}, s, step);
    }

    CHECK_EQ(static_cast<std::size_t>(1), weapons.projectiles().size());
    for (float flown = 0.0f; flown < 200.0f; flown += bolt_speed * step) {
        weapons.tick(WeaponInput{}, s, step);
    }

    CHECK(weapons.projectiles().empty());
}

// A shot that stands still (a modded speed of 0) or circles inside the range
// ends at the age cap.
void weapon_bolt_age_test() {
    constexpr int plasma = 8;
    constexpr float step = 0.5f;

    const WeaponTable table = WeaponTable::shipped();
    retroeng::physics::CollisionWorld world;
    Target robot{Vec3{}, 1.0f};
    const Shooter s;

    WeaponSystem weapons(table, world);
    weapons.enemy_fire(robot, table.ammo[plasma], Vec3{},
                       Vec3{0.0f, 0.0f, -1.0f}, 0.0f);
    weapons.tick(WeaponInput{}, s, step);
    CHECK_EQ(static_cast<std::size_t>(1), weapons.projectiles().size());
    for (float time = 0.0f; time < Projectile::max_flight; time += step) {
        weapons.tick(WeaponInput{}, s, step);
    }

    CHECK(weapons.projectiles().empty());

    // The slowest shipped bolt reaches its range well before the cap.
    constexpr float slowest = 800.0f;
    CHECK(Projectile::max_flight > 4.0f * Projectile::flight_range / slowest);
    CHECK(Projectile::spent(Vec3{}, Vec3{100.0f, 0.0f, 0.0f},
                            Projectile::max_flight));
}

// The shotgun's blast sits 50 back along the shot as every shot's (0x123433,
// #81): beside a small target it deals the direct hit alone.
void weapon_shotgun_blast_test() {
    constexpr int shotgun = 4;
    constexpr int shells = 1;

    const WeaponTable table = WeaponTable::shipped();
    retroeng::physics::CollisionWorld world;
    DamageTargets targets;
    Target enemy{Vec3{0.0f, 0.0f, -500.0f}, 20.0f};
    targets.add(&enemy);
    Target near_by{Vec3{0.0f, 30.0f, -450.0f}, 5.0f};
    targets.add(&near_by);

    WeaponSystem weapons(table, world, &targets);
    weapons.inventory().grant(shotgun);
    weapons.inventory().add_ammo(shells, 1);
    CHECK(weapons.fire_record(shotgun, Shooter{}) == FireResult::Fired);
    // The shot lands, its blast follows 0.375 s later (0x12433a).
    for (int i = 0; i < 36; ++i) {
        weapons.tick(WeaponInput{}, Shooter{}, 1.0f / 60.0f);
    }

    // Struck at -480, the blast at -430: 70 from the one hit, 50 - 70 + 40 is
    // under half; 36 from the other.
    CHECK_EQ(1, enemy.hits);
    CHECK(enemy.last.kind == DamageKind::Direct);
    CHECK_EQ(1, near_by.hits);
    CHECK(near(90.0f - std::sqrt(1300.0f), near_by.last.points, 1e-2f));
}

void weapon_remote_fire_test() {
    const WeaponTable table = weapon_system_table();
    retroeng::physics::CollisionWorld world;
    DamageTargets targets;
    Target victim{Vec3{0.0f, 0.0f, -400.0f}, 20.0f};
    targets.add(&victim);

    WeaponSystem weapons(table, world, &targets);
    CHECK(!weapons.remote_fire(99, Vec3{}, Vec3{0.0f, 0.0f, -1.0f}));
    CHECK(!weapons.remote_fire(1, Vec3{}, Vec3{}));
    CHECK(!weapons.remote_fire(5, Vec3{}, Vec3{0.0f, 0.0f, -1.0f}));

    // A hitscan hit on a body: drawn, heard, no damage, and its puff (DOS's
    // FUN_0012311f shows one on anything but the soldier).
    CHECK(weapons.remote_fire(1, Vec3{}, Vec3{0.0f, 0.0f, -1.0f}));
    CHECK_EQ(0, victim.hits);
    CHECK_EQ(static_cast<std::size_t>(1), weapons.puffs().size());

    // A bolt flies as its own and goes off without hurting anybody.
    CHECK(weapons.remote_fire(3, Vec3{}, Vec3{0.0f, 0.0f, -1.0f}));
    CHECK_EQ(static_cast<std::size_t>(1), weapons.projectiles().size());
    CHECK(weapons.projectiles()[0].harmless);
    const Shooter s;
    for (int i = 0; i < 5; ++i) {
        weapons.tick(WeaponInput{}, s, 0.1f);
    }

    CHECK(weapons.projectiles().empty());
    CHECK_EQ(0, victim.hits);
}

void weapon_rocket_eye_test() {
    const WeaponTable table = weapon_system_table();
    retroeng::physics::CollisionWorld world;
    WeaponSystem weapons(table, world);
    const Shooter s;

    // RUN held launches a followed rocket (ammo flag 8).
    CHECK(weapons.fire_record(3, s, true) == FireResult::Fired);
    CHECK(weapons.projectiles()[0].followed);
    const std::optional<skynet::weapons::RocketEye> eye =
        weapons.rocket_eye();
    CHECK(eye.has_value());
    if (eye) {
        // 120 behind and 10 above the rocket at (5, 0, -20), looking -z.
        CHECK(near(5.0f, eye->eye.x));
        CHECK(near(10.0f, eye->eye.y));
        CHECK(near(100.0f, eye->eye.z));
        CHECK(near(-1.0f, eye->forward.z));
    }

    // Letting RUN go drops the rocket eye.
    weapons.tick(WeaponInput{}, s, 1.0f / 60.0f);
    CHECK(!weapons.projectiles()[0].followed);
    CHECK(!weapons.rocket_eye().has_value());
}

void weapon_blast_at_test() {
    const WeaponTable table = weapon_system_table();
    retroeng::physics::CollisionWorld world;
    DamageTargets targets;
    Target a{Vec3{}, 5.0f};
    Target b{Vec3{0.0f, 0.0f, 30.0f}, 5.0f};
    Target player{Vec3{0.0f, 0.0f, 60.0f}, 30.0f};
    targets.add(&a);
    targets.add(&b);

    WeaponSystem weapons(table, world, &targets);
    weapons.player = &player;
    std::vector<ShotReport> reports;
    weapons.reported = [&](const ShotReport& r) { reports.push_back(r); };

    weapons.blast_at(Vec3{}, 100.0f, nullptr, 7,
                     [&](Damageable& t) { return &t == &b; });
    CHECK_EQ(1, a.hits);
    CHECK(near(140.0f, a.last.points));
    CHECK(a.last.kind == DamageKind::Blast);
    CHECK(!a.last.scaled);
    CHECK_EQ(0, b.hits);  // spared
    CHECK_EQ(1, player.hits);
    CHECK(near(80.0f, player.last.points));

    CHECK_EQ(static_cast<std::size_t>(2), reports.size());
    CHECK(std::string(reports[0].what) == "blast");
    CHECK_EQ(7, reports[0].weapon);
    CHECK(reports[0].target == &a);
    CHECK(std::string(reports[1].what) == "blast-self");
    CHECK(reports[1].target == &player);

    // The target that took the direct hit is left out.
    weapons.blast_at(Vec3{}, 100.0f, &a);
    CHECK_EQ(1, a.hits);
    CHECK_EQ(2, player.hits);

    weapons.clear();
    CHECK(weapons.projectiles().empty());
    CHECK(weapons.effects().empty());
    CHECK(weapons.blasts().empty());
    CHECK_EQ(0, weapons.pieces.active_count());
}

void weapon_mounted_test() {
    const WeaponTable table = weapon_system_table();
    retroeng::physics::CollisionWorld world;
    WeaponSystem weapons(table, world);
    TestMount mount;
    weapons.mount = &mount;

    WeaponInput input;
    input.fire = true;
    input.throw_item = true;  // the pod is held back by this mount
    input.select = 0;         // the weapon keys do nothing in a vehicle

    const Shooter s;
    weapons.tick(input, s, 0.1f);

    CHECK_EQ(1, mount.ticks);
    CHECK_EQ(1, mount.fired_count);
    CHECK(!mount.fired_secondary);
    CHECK(mount.fired_result == FireResult::Fired);
    CHECK_EQ(1, weapons.inventory().primary());
    CHECK_EQ(static_cast<std::size_t>(1), weapons.projectiles().size());

    // The mirrored barrel fires from x -5; the shot flies this same tick.
    const Projectile& rocket = weapons.projectiles()[0];
    CHECK(near(-5.0f, rocket.position.x));
    CHECK(near(-140.0f, rocket.position.z));
    CHECK(near(-1200.0f, rocket.velocity.z));
}

/// The gun's tick and placement (simulation thread) touch none of the art the
/// draw (frame-build thread) loads and caches: a tick of a gun not drawn yet
/// made its frames' textures in the cache the build thread was reading.
/// Needs a GPU (lavapipe) and the data.
void view_model_sim_side_test() {
    using skynet::weapons::ViewModel;
    using retroeng::platform::Visibility;
    using retroeng::platform::Window;
    using retroeng::platform::WindowOptions;
    using retroeng::render::Renderer;

    const char* folder = std::getenv("SKYNET_TEST_DATA");
    if (folder == nullptr) {
        return;
    }
    const std::unique_ptr<skynet::formats::GameData> data =
        skynet::formats::GameData::open(folder);
    if (!data) {
        return;
    }

    Window window;
    WindowOptions options;
    options.visibility = Visibility::Hidden;
    if (!window.create("view model", 64, 64, options)) {
        return;
    }
    std::unique_ptr<Renderer> renderer;
    try {
        renderer = std::make_unique<Renderer>(window);
    } catch (const std::runtime_error&) {
        return;
    }

    const WeaponTable table = WeaponTable::load(*data);
    ViewModel gun(*renderer, *data, table);

    // Every gun ticked and placed: no texture made.
    constexpr int guns = 14;
    constexpr int width = 320;
    constexpr int height = 200;
    constexpr int drawn = 1;
    constexpr float tick_seconds = 1.0f / 60.0f;
    const int textures = renderer->texture_count();
    for (int record = 0; record < guns; ++record) {
        ViewModelState state;
        state.record = record;
        gun.tick(tick_seconds, state);
        CHECK(gun.placed(state, ViewModelPose{}, width, height).has_value());
    }
    CHECK_EQ(textures, renderer->texture_count());

    // The tick still knows each gun's frames: a shot animates the UZI.
    ViewModelState uzi;
    uzi.record = drawn;
    gun.tick(tick_seconds, uzi);
    gun.animation().fire();
    gun.tick(tick_seconds, uzi);
    CHECK(gun.pose().fire_progress >= 0.0f);
}

}  // namespace

void view_model_motion_test() {
    using skynet::weapons::ViewModelSidecar;
    using skynet::weapons::ViewModelMotion;

    // The kick: up to its peak at 0.15 of the shot, then eased back to 0; none
    // outside a shot.
    CHECK(near(0.0f, ViewModelMotion::kick(-1.0f), 1e-6f));
    CHECK(near(0.0f, ViewModelMotion::kick(0.0f), 1e-6f));
    CHECK(near(1.0f, ViewModelMotion::kick(ViewModelMotion::kick_peak), 1e-6f));
    CHECK(near(0.5f, ViewModelMotion::kick(0.075f), 1e-6f));
    CHECK(near(0.0f, ViewModelMotion::kick(1.0f), 1e-6f));
    const float after_peak = ViewModelMotion::kick(0.5f);
    CHECK((after_peak > 0.0f && after_peak < 1.0f));

    // The DOS flash shows on frame 1, or on frame 0 for a gun without fire
    // frames in the shot's first half; the pipe has none.
    CHECK(ViewModelMotion::flashes(1, 0.1f, false));
    CHECK(ViewModelMotion::flashes(0, 0.2f, false));
    CHECK(!ViewModelMotion::flashes(0, 0.8f, false));
    CHECK(!ViewModelMotion::flashes(1, 0.1f, true));

    // The reference frame is 4:3 with the classic panel; a taller view's panel
    // takes more of its height, so a gun there moves up to keep its place.
    const ViewModelMotion::Frame reference = ViewModelMotion::Frame::reference();
    CHECK(near(4.0f / 3.0f, reference.aspect, 1e-5f));
    CHECK(near(0.0f, ViewModelMotion::panel_lift(reference, 24.0f), 1e-6f));
    const ViewModelMotion::Frame wide = ViewModelMotion::Frame::of(
        1920, 1080, skynet::hud::HudStyle::Classic,
        reference.tan_half_fov_y);
    CHECK(wide.gap < reference.gap);
    CHECK(ViewModelMotion::panel_lift(wide, 24.0f) > 0.0f);

    // The model's box centre lands on the sidecar's offset at rest, sized to
    // fit_length over its longest side when the sidecar names no scale.
    ViewModelSidecar sidecar;
    sidecar.offset = retroeng::Vec3{6.0f, -9.0f, -24.0f};
    sidecar.sway = 0.0f;
    sidecar.recoil_back = 0.0f;
    sidecar.recoil_pitch = 0.0f;
    sidecar.rotation = retroeng::Vec3{};
    const auto box = std::make_pair(retroeng::Vec3{-4.0f, -1.0f, -8.0f},
                                    retroeng::Vec3{4.0f, 1.0f, 8.0f});
    const retroeng::Mat4 rest = ViewModelMotion::local(
        sidecar, box, ViewModelMotion::rest(), reference);
    const retroeng::Vec3 centre = rest.transform_point(
        retroeng::Vec3{0.0f, 0.0f, 0.0f});
    CHECK(near(6.0f, centre.x, 1e-3f));
    CHECK(near(-9.0f, centre.y, 1e-3f));
    CHECK(near(-24.0f, centre.z, 1e-3f));
    // 16 units over the longest side (16 glTF units wide here).
    const retroeng::Vec3 corner = rest.transform_point(
        retroeng::Vec3{4.0f, 1.0f, 8.0f});
    CHECK(near(6.0f + 4.0f, corner.x, 1e-3f));
    CHECK(near(-9.0f + 1.0f, corner.y, 1e-3f));
    CHECK(near(-24.0f + 8.0f, corner.z, 1e-3f));

    // A shot's peak pushes the gun back by recoilBack; a throw lowers it by
    // dip_drop; the pipe swings instead.
    sidecar.recoil_back = 2.0f;
    ViewModelMotion::Input peak;
    peak.fire = ViewModelMotion::kick_peak;
    const retroeng::Vec3 kicked = ViewModelMotion::local(sidecar, box, peak,
                                                         reference)
                                     .transform_point({});
    CHECK(near(-24.0f + 2.0f, kicked.z, 1e-3f));
    ViewModelMotion::Input thrown;
    thrown.throw_dip = 1.0f;
    const retroeng::Vec3 low =
        ViewModelMotion::local(sidecar, box, thrown, reference)
            .transform_point({});
    CHECK(near(-9.0f - ViewModelMotion::dip_drop, low.y, 1e-3f));

    ViewModelSidecar pipe = sidecar;
    pipe.swing = 70.0f;
    ViewModelMotion::Input swing;
    swing.fire = 0.5f;
    swing.melee = true;
    const retroeng::Mat4 swung = ViewModelMotion::local(pipe, box, swing, reference);
    CHECK(!(swung == rest));

    // The sidecar's offset_wide takes over from 16:9.
    ViewModelSidecar levels;
    levels.offset = retroeng::Vec3{0.0f, 0.0f, -20.0f};
    levels.offset_wide = retroeng::Vec3{0.0f, 0.0f, -40.0f};
    CHECK(near(-20.0f, levels.offset_for(4.0f / 3.0f).z, 1e-5f));
    CHECK(near(-40.0f, levels.offset_for(16.0f / 9.0f).z, 1e-5f));
    const float middle = levels.offset_for(1.5f).z;
    CHECK((middle < -20.0f && middle > -40.0f));

    // The animation's shot clock feeds the kick, and it starts over with a new
    // gun.
    ViewModelAnimation a;
    a.tick(0.0f, 1, 4, 0.2f);
    CHECK(near(-1.0f, a.fire_progress(), 1e-6f));
    a.fire();
    a.tick(0.1f, 1, 4, 0.2f);
    CHECK((a.fire_progress() > 0.0f && a.fire_progress() < 1.0f));
    CHECK(a.clock() > 0.0f);
    a.tick(0.01f, 2, 4, 0.2f);  // another gun
    CHECK(near(-1.0f, a.fire_progress(), 1e-6f));
}

TEST_SUITE("weapons") {

TEST_CASE("weapons: blast test") {
    blast_test();
}

TEST_CASE("weapons: ray sphere test") {
    ray_sphere_test();
}

TEST_CASE("weapons: damage targets test") {
    damage_targets_test();
}

TEST_CASE("weapons: ammo record test") {
    ammo_record_test();
}

TEST_CASE("weapons: weapon record test") {
    weapon_record_test();
}

TEST_CASE("weapons: weapon table test") {
    weapon_table_test();
}

TEST_CASE("weapons: shipped table test") {
    shipped_table_test();
}

TEST_CASE("weapons: inventory start test") {
    inventory_start_test();
}

TEST_CASE("weapons: inventory ammo test") {
    inventory_ammo_test();
}

TEST_CASE("weapons: inventory select test") {
    inventory_select_test();
}

TEST_CASE("weapons: inventory fire test") {
    inventory_fire_test();
}

TEST_CASE("weapons: inventory throw test") {
    inventory_throw_test();
}

TEST_CASE("weapons: inventory take test") {
    inventory_take_test();
}

TEST_CASE("weapons: inventory save test") {
    inventory_save_test();
}

TEST_CASE("weapons: projectile bounce test") {
    projectile_bounce_test();
}

TEST_CASE("weapons: projectile lobbed test") {
    projectile_lobbed_test();
}

TEST_CASE("weapons: effect test") {
    effect_test();
}

TEST_CASE("weapons: piece types test") {
    piece_types_test();
}

TEST_CASE("weapons: pieces burst settle and expire test") {
    pieces_burst_settle_and_expire_test();
}

TEST_CASE("weapons: pieces pool limit test") {
    pieces_pool_limit_test();
}

TEST_CASE("weapons: piece frames test") {
    piece_frames_test();
}

TEST_CASE("weapons: view model frame length test") {
    view_model_frame_length_test();
}

TEST_CASE("weapons: view model switch gun test") {
    view_model_switch_gun_test();
}

TEST_CASE("weapons: view model throw test") {
    view_model_throw_test();
}

TEST_CASE("weapons: view model state test") {
    view_model_state_test();
}

TEST_CASE("weapons: view model pose test") {
    view_model_pose_test();
}

TEST_CASE("weapons: view model layout test") {
    view_model_layout_test();
}

TEST_CASE("weapons: view model throw lowers test") {
    view_model_throw_lowers_test();
}

TEST_CASE("weapons: view model godot view x test") {
    view_model_godot_view_x_test();
}

TEST_CASE("weapons: view model motion test") {
    view_model_motion_test();
}

TEST_CASE("weapons: weapon basis test") {
    weapon_basis_test();
}

TEST_CASE("weapons: weapon hitscan test") {
    weapon_hitscan_test();
}

TEST_CASE("weapons: weapon wall test") {
    weapon_wall_test();
}

TEST_CASE("weapons: weapon own flash test") {
    weapon_own_flash_test();
}

TEST_CASE("weapons: weapon melee test") {
    weapon_melee_test();
}

TEST_CASE("weapons: weapon projectile blast test") {
    weapon_projectile_blast_test();
}

TEST_CASE("weapons: weapon aimed robot test") {
    weapon_aimed_robot_test();
}

TEST_CASE("weapons: weapon throw test") {
    weapon_throw_test();
}

TEST_CASE("weapons: weapon enemy fire test") {
    weapon_enemy_fire_test();
}

TEST_CASE("weapons: weapon bolt range test") {
    weapon_bolt_range_test();
}

TEST_CASE("weapons: weapon bolt age test") {
    weapon_bolt_age_test();
}

TEST_CASE("weapons: weapon shotgun blast test") {
    weapon_shotgun_blast_test();
}

TEST_CASE("weapons: weapon remote fire test") {
    weapon_remote_fire_test();
}

TEST_CASE("weapons: weapon rocket eye test") {
    weapon_rocket_eye_test();
}

TEST_CASE("weapons: weapon blast at test") {
    weapon_blast_at_test();
}

TEST_CASE("weapons: weapon mounted test") {
    weapon_mounted_test();
}

TEST_CASE("weapons: view model sim side test") {
    view_model_sim_side_test();
}

}  // TEST_SUITE

}  // namespace skynet_tests
