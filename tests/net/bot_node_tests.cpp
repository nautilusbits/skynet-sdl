// Port of SkyNet.Game.Tests/Net/BotNodeTests.cs: phase 3 of the smarter-AI
// plan: the bots' nodes (SeekItem, Fight, Chase, Retreat), their reaction to
// hits and shots, item goals by value over travel time, the weapon order, the
// vehicle claims, the aim, the traits and the seed, on small built worlds.
//
// Not ported: Handing_bots_a_noise_allocates_nothing (a GC count; the C++
// walk of a std::map allocates nothing by construction).

#include "support/test_support.h"

#include <array>
#include <cmath>
#include <deque>
#include <memory>
#include <optional>
#include <random>
#include <string>
#include <utility>
#include <vector>

#include "retroeng/net/loopback_transport.h"
#include "retroeng/net/net_endpoint.h"
#include "retroeng/physics/collision_world.h"
#include "retroeng/physics/primitives.h"
#include "retroeng/physics/triangle_grid.h"
#include "net/bot_aim.h"
#include "net/bot_brain.h"
#include "net/bot_traits.h"
#include "net/dm_arena.h"
#include "net/dm_bots.h"
#include "net/dm_host.h"
#include "net/dm_protocol.h"
#include "net/dm_server.h"
#include "gameplay/player/player_controller.h"
#include "gameplay/weapons/weapon_data.h"

namespace skynet_tests {

namespace {

using namespace skynet::net;
using retroeng::Vec3;
using retroeng::physics::CollisionWorld;
using retroeng::physics::Triangle;
using retroeng::physics::TriangleGrid;
using skynet::player::PlayerController;

constexpr float dt = 1.0f / 60.0f;
constexpr float pi = 3.14159265358979323846f;
constexpr int enemy_id = 2;
/// Item sprites (PickupTable's DOS table): bullets, 50% health, UZI, LASER
/// RIFLE.
constexpr int bullets = 25601;
constexpr int health50 = 27399;
constexpr int uzi = 25737;
constexpr int laser_rifle = 25611;

const skynet::weapons::WeaponTable& weapons() {
    static const skynet::weapons::WeaponTable table =
        skynet::weapons::WeaponTable::shipped();
    return table;
}

/// The shots it fires; poses go to the server.
struct Quiet : BotOutput {
    DmServer* server = nullptr;
    std::vector<Vec3> shots;

    void pose(int id, const Vec3& feet, float yaw, float pitch,
              int flags) override {
        server->pose(id, feet, yaw, pitch, flags);
    }
    void fire(int, int, const Vec3&, const Vec3& dir) override {
        shots.push_back(dir);
    }
    void hit(int, int, float, int) override {}
    void self_hit(int, float, int) override {}
    void pickup(int, int) override {}
};

void quad(std::vector<Triangle>& into, const Vec3& a, const Vec3& b,
          const Vec3& c, const Vec3& d) {
    into.push_back(Triangle{a, b, c});
    into.push_back(Triangle{a, c, d});
}

/// A floor from -8000 to 8000; `wall`: a wall across -Z at z = -500 from x
/// -400 to 400, 300 high.
struct World {
    TriangleGrid grid;
    CollisionWorld world;

    explicit World(bool wall = false) : grid(triangles(wall)) {
        world.add(grid);
    }

    static std::vector<Triangle> triangles(bool wall) {
        std::vector<Triangle> t;
        quad(t, Vec3{-8000.0f, 0.0f, -8000.0f}, Vec3{8000.0f, 0.0f, -8000.0f},
             Vec3{8000.0f, 0.0f, 8000.0f}, Vec3{-8000.0f, 0.0f, 8000.0f});
        if (wall) {
            quad(t, Vec3{-400.0f, 0.0f, -500.0f}, Vec3{400.0f, 0.0f, -500.0f},
                 Vec3{400.0f, 300.0f, -500.0f}, Vec3{-400.0f, 300.0f, -500.0f});
        }
        return t;
    }
};

DmArena one_spawn_arena() {
    DmArena arena;
    arena.map = 605;
    arena.spawns = {DmSpawn{Vec3{0.0f, 1.0f, 0.0f}, 0.0f}};
    return arena;
}

/// A bot (-1) at the origin facing -Z, an enemy human (2) at `enemy` (none:
/// dead, far away), the arena's one spawn under the bot.
struct Setup {
    World world;
    DmServer server;
    std::mt19937 rng{7};
    Quiet out;
    std::unique_ptr<BotBrain> bot;

    explicit Setup(std::optional<Vec3> enemy, int skill = 1,
                   bool wall = false)
        : world(wall), server(DmSettings{}, 1) {
        server.set_arena(one_spawn_arena());
        DmPlayer* h = server.add_human(enemy_id, "H", DmClass::Human);
        h->alive = enemy.has_value();
        h->position = enemy.value_or(Vec3{0.0f, 0.0f, 7900.0f});
        DmPlayer* b = server.add_bot(DmClass::Human);
        b->alive = true;
        bot = std::make_unique<BotBrain>(b->id, skill, world.world, weapons(),
                                         rng);
        bot->spawn(Vec3{0.0f, 1.0f, 0.0f}, 0.0f);
        b->position = bot->body().position;
        out.server = &server;
    }

    DmPlayer& me() { return server.players().at(bot->id()); }
    DmPlayer& enemy() { return server.players().at(enemy_id); }

    void run(float seconds) {
        for (float t = 0.0f; t < seconds; t += dt) {
            server.update(dt);
            bot->step(dt, server, out);
            bot->step_shots(dt, server, out);
        }
    }
};

float wrap(float a) { return BotAim::wrap(a); }

/// A loopback host with its server and bots, as a match wires it.
struct Match {
    retroeng::net::LoopbackNetwork net;
    World world;
    DmServer server;
    retroeng::net::NetEndpoint endpoint;
    DmHost host;
    std::unique_ptr<DmBots> bots;

    Match(const DmSettings& settings, const DmArena& arena, bool wall)
        : world(wall),
          server(settings, 1),
          endpoint(net.listen(0, DmProtocol::max_peers)),
          host(endpoint, server, std::string("HOST"), DmClass::Human) {
        server.set_arena(arena);
        host.report_level_ready();
    }

    void start(std::optional<int> seed) {
        bots = DmBots::start(host, world.world, weapons(), seed);
    }

    void update(int ticks) {
        for (int i = 0; i < ticks; ++i) {
            host.update(dt);
        }
    }
};

// ---- nodes ----

void enemy_in_view_starts_a_fight() {
    Setup s(Vec3{0.0f, 0.0f, -1200.0f});
    CHECK(s.bot->state() == BotState::SeekItem);
    s.bot->think(s.server, s.out);
    CHECK(s.bot->state() == BotState::Fight);
    CHECK(s.bot->senses().target() == std::optional<int>(enemy_id));
}

void lost_enemy_is_chased_then_given_up() {
    Setup s(Vec3{-1000.0f, 0.0f, -900.0f}, 1, true);
    s.bot->think(s.server, s.out);
    CHECK(s.bot->state() == BotState::Fight);

    // Behind the wall, then out of sight range.
    s.enemy().position = Vec3{0.0f, 0.0f, -8000.0f};
    s.bot->think(s.server, s.out);
    CHECK(s.bot->state() == BotState::Chase);
    CHECK((s.bot->senses().last_seen() == Vec3{-1000.0f, 0.0f, -900.0f}));

    // It walks to the last seen place and, nobody there, goes back to seeking.
    float nearest = 1e9f;
    for (float t = 0.0f; t < 8.0f; t += dt) {
        s.run(dt / 2.0f);
        nearest = std::min(nearest, std::hypot(s.bot->body().position.x + 1000.0f,
                                               s.bot->body().position.z + 900.0f));
    }

    CHECK(!s.bot->senses().target().has_value());
    CHECK(s.bot->state() == BotState::SeekItem);
    CHECK(nearest < BotGoals::goal_reached + 10.0f);
}

void hurt_bot_retreats_and_comes_back() {
    Setup s(Vec3{0.0f, 0.0f, -1200.0f});
    s.server.drop(health50, Vec3{0.0f, 0.0f, -900.0f});  // towards the enemy
    s.server.drop(health50, Vec3{0.0f, 0.0f, 1500.0f});  // away from it
    s.me().health = 0.1f * DmProtocol::dos_health;
    s.bot->think(s.server, s.out);
    CHECK(s.bot->state() == BotState::Retreat);
    CHECK((s.bot->goals().goal() == std::optional<Vec3>(Vec3{0.0f, 0.0f, 1500.0f})));

    // Still in sight while it runs: it shoots back.
    s.run(3.0f);
    CHECK(s.bot->state() == BotState::Retreat);
    CHECK(!s.out.shots.empty());
    CHECK(s.bot->body().position.z > 300.0f);

    // Healed: back into the fight.
    s.me().health = DmProtocol::dos_health;
    s.bot->think(s.server, s.out);
    CHECK(s.bot->state() == BotState::Fight);
}

void outgunned_it_retreats() {
    {
        // UZI against a PLASMA CANNON, half the bar left.
        Setup s(Vec3{0.0f, 0.0f, -1200.0f});
        s.bot->hold(1);
        s.enemy().weapon = 11;
        s.me().health = 0.5f * DmProtocol::dos_health;
        s.bot->think(s.server, s.out);
        CHECK(s.bot->state() == BotState::Retreat);
    }
    {
        // The same health with the same gun: it fights.
        Setup s(Vec3{0.0f, 0.0f, -1200.0f});
        s.bot->hold(11);
        s.enemy().weapon = 11;
        s.me().health = 0.5f * DmProtocol::dos_health;
        s.bot->think(s.server, s.out);
        CHECK(s.bot->state() == BotState::Fight);
    }
}

/// Defect on HEAD: a shot from out of sight was ignored (no target, the view
/// stayed). Through the host and its bots, as a match wires it.
void shot_from_behind_turns_it_round() {
    DmSettings settings;
    settings.bots = 1;
    Match m(settings, one_spawn_arena(), false);
    DmPlayer& me = m.server.players().at(m.host.local_id());
    me.alive = true;
    me.position = Vec3{0.0f, 0.0f, BotSenses::see_range + 900.0f};  // behind, beyond sight
    m.start(5);
    CHECK_EQ(std::size_t{1}, m.bots->brains().size());
    if (m.bots->brains().size() != 1) {
        return;
    }
    const int id = m.bots->brains().begin()->first;
    BotBrain& bot = *m.bots->brains().begin()->second;
    bot.spawn(Vec3{0.0f, 1.0f, 0.0f}, 0.0f);

    CHECK(m.server.hit(id, 10.0f, m.host.local_id(), 1));
    m.update(120);

    CHECK(bot.senses().target() == std::optional<int>(m.host.local_id()));
    CHECK(std::fabs(wrap(bot.body().yaw - pi)) < 0.5f);
    CHECK(bot.body().position.z > 200.0f);
    CHECK(bot.state() == BotState::Chase);
}

void heard_shot_is_looked_into() {
    Setup s(std::nullopt);
    s.bot->hear(enemy_id, Vec3{3500.0f, 0.0f, 0.0f}, NoiseKind::Shot);
    s.bot->think(s.server, s.out);
    CHECK(s.bot->state() == BotState::SeekItem);

    s.bot->hear(enemy_id, Vec3{1500.0f, 0.0f, 0.0f}, NoiseKind::Shot);
    s.bot->think(s.server, s.out);
    CHECK(s.bot->state() == BotState::Chase);
    s.run(2.0f);
    CHECK(s.bot->body().position.x > 300.0f);
    CHECK(std::fabs(wrap(s.bot->body().yaw + pi / 2.0f)) < 0.5f);  // facing +X
}

void strafes_only_in_a_fight() {
    {
        Setup s(std::nullopt);
        DmArena arena = one_spawn_arena();
        arena.spawns.push_back(DmSpawn{Vec3{0.0f, 1.0f, -3000.0f}, 0.0f});
        s.server.set_arena(arena);
        float top = 0.0f;
        bool seeking = true;
        for (float t = 0.0f; t < 3.0f; t += dt) {
            s.run(dt);
            top = std::max(top, std::hypot(s.bot->body().velocity.x,
                                           s.bot->body().velocity.z));
            seeking = seeking && s.bot->state() == BotState::SeekItem;
        }

        CHECK(seeking);
        CHECK((top > 100.0f && top <= PlayerController::walk_speed + 1.0f));
    }
    {
        // Fighting, it runs sideways.
        Setup s(Vec3{0.0f, 0.0f, -700.0f});
        s.bot->hold(1);  // the UZI's range: 700
        s.run(1.0f);
        CHECK(s.bot->state() == BotState::Fight);
        const Vec3 to = (s.enemy().position - s.bot->body().position).normalized();
        CHECK(std::fabs(dot(s.bot->legs().want().normalized(), to)) < 0.6f);
    }
}

// ---- goals ----

void goes_for_what_it_needs() {
    Setup s(std::nullopt);
    s.bot->hold(1);
    s.server.drop(bullets, Vec3{0.0f, 0.0f, -600.0f});
    s.server.drop(health50, Vec3{0.0f, 0.0f, 2500.0f});
    s.server.drop(laser_rifle, Vec3{2500.0f, 0.0f, 0.0f});

    // Hurt: the health.
    s.me().health = 0.3f * DmProtocol::dos_health;
    s.bot->pick_goal(s.server);
    CHECK((s.bot->goals().goal() == std::optional<Vec3>(Vec3{0.0f, 0.0f, 2500.0f})));

    // Well: the better gun.
    s.me().health = DmProtocol::dos_health;
    s.bot->pick_goal(s.server);
    CHECK((s.bot->goals().goal() == std::optional<Vec3>(Vec3{2500.0f, 0.0f, 0.0f})));

    // A better gun in hand: the rifle is only ammo, the near bullets win.
    s.bot->hold(11);
    s.bot->pick_goal(s.server);
    CHECK((s.bot->goals().goal() == std::optional<Vec3>(Vec3{0.0f, 0.0f, -600.0f})));
}

void nearer_item_wins_taken_one_waits() {
    Setup s(std::nullopt);
    const DmPickup far = *s.server.drop(bullets, Vec3{0.0f, 0.0f, -3000.0f});
    const DmPickup near = *s.server.drop(bullets, Vec3{0.0f, 0.0f, 1000.0f});
    s.bot->pick_goal(s.server);
    CHECK((s.bot->goals().goal() == std::optional<Vec3>(near.position)));

    // It took the near one (the server puts it back; the bot waits for the
    // respawn time).
    s.bot->took(near, s.server.now());
    s.bot->pick_goal(s.server);
    CHECK((s.bot->goals().goal() == std::optional<Vec3>(far.position)));
    s.server.update(DmProtocol::pickup_respawn + 0.5);
    s.bot->pick_goal(s.server);
    CHECK((s.bot->goals().goal() == std::optional<Vec3>(near.position)));
}

/// Defect on HEAD: any carried weapon item went in hand, a worse one too.
void never_swaps_down() {
    Setup s(std::nullopt);
    s.bot->hold(7);
    s.bot->took(uzi);
    CHECK_EQ(7, s.bot->weapon());

    s.bot->hold(1);
    s.bot->took(laser_rifle);
    CHECK_EQ(7, s.bot->weapon());
}

void two_bots_do_not_rush_one_vehicle() {
    DmSettings settings;
    settings.items["jeeps"] = 1;
    DmServer server(settings, 1);
    DmArena arena = one_spawn_arena();
    arena.jeep_spots = {Vec3{1500.0f, 0.0f, 0.0f}};
    server.set_arena(arena);
    CHECK_EQ(std::size_t{1}, server.vehicles().size());
    if (server.vehicles().empty()) {
        return;
    }

    World world;
    BotClaims claims;
    std::deque<std::mt19937> rngs;
    std::vector<std::unique_ptr<BotBrain>> brains;
    for (int i = 0; i < 2; ++i) {
        DmPlayer* b = server.add_bot(DmClass::Human);
        rngs.emplace_back(7u + static_cast<unsigned>(i));
        brains.push_back(std::make_unique<BotBrain>(
            b->id, 1, world.world, weapons(), rngs.back(), nullptr,
            BotRides::none(), BotTraits::average(), &claims));
        brains.back()->spawn(Vec3{0.0f, 1.0f, static_cast<float>(i) * 200.0f},
                             0.0f);
        b->position = brains.back()->body().position;
    }

    for (auto& bot : brains) {
        bot->pick_goal(server);
    }

    const Vec3 jeep = server.vehicles().at(1).position;
    int heading_there = 0;
    for (auto& bot : brains) {
        heading_there += bot->goals().goal() == std::optional<Vec3>(jeep) ? 1 : 0;
    }
    CHECK_EQ(1, heading_there);
}

// ---- aim ----

void aim_error_settles() {
    BotAim aim(2.0f, 0.2f, 5.0f, AimLead::None);
    aim.acquire(0.3, 0.05f, 1.0f);
    const float first = aim.error().length();
    CHECK(first > 0.05f);
    for (int i = 0; i < 120; i++) {
        aim.track(Vec3{0.0f, 0.0f, 0.0f}, Vec3{0.0f, 0.0f, -1000.0f}, 0.0f,
                  0.0f, dt);
    }

    CHECK(aim.error().length() < first * 0.05f);
}

void crossing_target_drags_and_slow_shot_leads() {
    // Crossing to +X at 300/s: the yaw off the true bearing at the end.
    const auto yaw_off = [](AimLead lead, float speed) {
        BotAim aim(3.0f, 0.2f, 5.0f, lead);
        aim.acquire(0.3, 0.0f, 1.0f);
        float y = 0.0f;
        for (int i = 0; i < 120; i++) {
            y = aim.track(Vec3{0.0f, 0.0f, 0.0f},
                          Vec3{300.0f * static_cast<float>(i) * dt, 0.0f,
                               -1000.0f},
                          speed, 0.0f, dt)
                    .first;
        }
        return wrap(y - std::atan2(-300.0f * 119.0f * dt, 1000.0f));
    };

    // The aim trails (to the left of the true bearing); the lead puts it
    // ahead.
    CHECK(yaw_off(AimLead::None, 0.0f) > 0.02f);
    CHECK(yaw_off(AimLead::Slow, 1000.0f) < yaw_off(AimLead::None, 0.0f) - 0.1f);
}

void view_turns_no_faster_than_the_aim() {
    Setup s(Vec3{0.0f, 0.0f, 200.0f});  // right behind, near enough to feel
    const float before = s.bot->body().yaw;
    constexpr int ticks = 13;  // one think, then a few ticks
    for (int i = 0; i < ticks; i++) {
        s.run(dt / 2.0f);
    }

    const float turned = std::fabs(wrap(s.bot->body().yaw - before));
    CHECK(turned <= s.bot->senses().aim().turn_rate() * dt * ticks + 1e-3f);
    CHECK(turned > 0.0f);
}

// ---- traits and seed ----

void traits_by_name() {
    CHECK(BotTraits::for_name("T-800") == BotTraits::for_name("T-800-13"));
    CHECK(BotTraits::average() != BotTraits::for_name("T-800"));
    CHECK(BotTraits::average() == BotTraits::for_name("NOBODY"));
    for (const char* name : DmServer::bot_names()) {
        CHECK(BotTraits::average() != BotTraits::for_name(name));
    }
}

/// Ten seconds of two bots on the walled floor: where they end.
std::vector<Vec3> seeded_match(std::optional<int> seed, int& used) {
    DmSettings settings;
    settings.bots = 2;
    DmArena arena = one_spawn_arena();
    arena.spawns.push_back(DmSpawn{Vec3{2000.0f, 1.0f, -2000.0f}, 1.0f});
    Match m(settings, arena, true);
    m.server.players().at(m.host.local_id()).alive = false;
    m.start(seed);
    m.update(60 * 10);

    used = m.bots->seed();
    std::vector<Vec3> at;
    for (const auto& [id, b] : m.bots->brains()) {
        (void)id;
        at.push_back(b->body().position);
    }
    return at;
}

/// Defect on HEAD: without a seed the bots drew one and kept it nowhere, so a
/// match could not be played again. Now it is kept (and written into demos).
void unseeded_bots_replay_with_their_seed() {
    int seed = 0;
    const std::vector<Vec3> first = seeded_match(std::nullopt, seed);
    int again_seed = 0;
    const std::vector<Vec3> again = seeded_match(seed, again_seed);
    CHECK((first == again));
}

// ---- security review ----

/// A host with `bots` bots and one jeep at (2500, 0, 0), its own player dead.
std::unique_ptr<Match> jeep_match(int bots) {
    DmSettings settings;
    settings.bots = bots;
    settings.items["jeeps"] = 1;
    DmArena arena = one_spawn_arena();
    arena.spawns.push_back(DmSpawn{Vec3{0.0f, 1.0f, 400.0f}, 0.0f});
    arena.jeep_spots = {Vec3{2500.0f, 0.0f, 0.0f}};
    auto m = std::make_unique<Match>(settings, arena, false);
    m->server.players().at(m->host.local_id()).alive = false;
    m->start(3);
    return m;
}

/// A dead bot let go of the vehicle it headed for (it kept the claim until its
/// respawn).
void dead_bot_lets_go_of_its_vehicle() {
    auto m = jeep_match(2);
    CHECK_EQ(std::size_t{1}, m->server.vehicles().size());
    if (m->server.vehicles().empty()) {
        return;
    }

    const Vec3 jeep = m->server.vehicles().at(1).position;
    for (const auto& [id, b] : m->bots->brains()) {
        (void)id;
        b->pick_goal(m->server);
    }

    BotBrain* claimer = nullptr;
    BotBrain* other = nullptr;
    for (const auto& [id, b] : m->bots->brains()) {
        (void)id;
        (b->goals().goal() == std::optional<Vec3>(jeep) ? claimer : other) = b.get();
    }
    CHECK((claimer != nullptr && other != nullptr));
    if (claimer == nullptr || other == nullptr) {
        return;
    }

    CHECK(m->server.hit(claimer->id(), 5000.0f, m->host.local_id(), 1));
    other->pick_goal(m->server);
    CHECK((other->goals().goal() == std::optional<Vec3>(jeep)));
}

/// A new round draws a new seed (a dedicated server kept one for all its
/// rounds).
void new_seed_reseeds_every_brain() {
    auto a = jeep_match(1);
    a->bots->reseed(1234);
    CHECK_EQ(1234, a->bots->seed());
    auto b = jeep_match(1);
    b->bots->reseed(1234);
    for (int i = 0; i < 300; i++) {
        a->host.update(dt);
        b->host.update(dt);
    }

    CHECK((a->bots->brains().begin()->second->body().position ==
           b->bots->brains().begin()->second->body().position));
}

}  // namespace

TEST_SUITE("bot_node") {

TEST_CASE("bot_node: enemy in view starts a fight") {
    enemy_in_view_starts_a_fight();
}

TEST_CASE("bot_node: lost enemy is chased then given up") {
    lost_enemy_is_chased_then_given_up();
}

TEST_CASE("bot_node: hurt bot retreats and comes back") {
    hurt_bot_retreats_and_comes_back();
}

TEST_CASE("bot_node: outgunned it retreats") {
    outgunned_it_retreats();
}

TEST_CASE("bot_node: shot from behind turns it round") {
    shot_from_behind_turns_it_round();
}

TEST_CASE("bot_node: heard shot is looked into") {
    heard_shot_is_looked_into();
}

TEST_CASE("bot_node: strafes only in a fight") {
    strafes_only_in_a_fight();
}

TEST_CASE("bot_node: goes for what it needs") {
    goes_for_what_it_needs();
}

TEST_CASE("bot_node: nearer item wins taken one waits") {
    nearer_item_wins_taken_one_waits();
}

TEST_CASE("bot_node: never swaps down") {
    never_swaps_down();
}

TEST_CASE("bot_node: two bots do not rush one vehicle") {
    two_bots_do_not_rush_one_vehicle();
}

TEST_CASE("bot_node: aim error settles") {
    aim_error_settles();
}

TEST_CASE("bot_node: crossing target drags and slow shot leads") {
    crossing_target_drags_and_slow_shot_leads();
}

TEST_CASE("bot_node: view turns no faster than the aim") {
    view_turns_no_faster_than_the_aim();
}

TEST_CASE("bot_node: traits by name") {
    traits_by_name();
}

TEST_CASE("bot_node: unseeded bots replay with their seed") {
    unseeded_bots_replay_with_their_seed();
}

TEST_CASE("bot_node: dead bot lets go of its vehicle") {
    dead_bot_lets_go_of_its_vehicle();
}

TEST_CASE("bot_node: new seed reseeds every brain") {
    new_seed_reseeds_every_brain();
}

}  // TEST_SUITE

}  // namespace skynet_tests
