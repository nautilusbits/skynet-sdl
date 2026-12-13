#include "support/test_support.h"

#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <random>
#include <string>
#include <utility>
#include <vector>

#include "support/bytes_builder.h"
#include "retroeng/core/file_io.h"
#include "retroeng/core/mounts.h"
#include "retroeng/core/sim_random.h"
#include "retroeng/core/virtual_file_system.h"
#include "retroeng/physics/collision_world.h"
#include "retroeng/physics/primitives.h"
#include "data/game_tables.h"
#include "formats/ais_data.h"
#include "formats/game_data.h"
#include "formats/map_file.h"
#include "formats/model3d.h"
#include "gameplay/enemies/ais_brain.h"
#include "gameplay/enemies/difficulty.h"
#include "gameplay/enemies/enemy.h"
#include "gameplay/enemies/enemy_models.h"
#include "gameplay/enemies/enemy_part.h"
#include "world/behaviour/path_vehicle.h"
#include "gameplay/enemies/wreckage.h"
#include "gameplay/enemies/robot_anims.h"
#include "world/behaviour/tick_window.h"

namespace skynet_tests {

using skynet::formats::AisAnimBlock;
using skynet::formats::AisAnimFrame;
using skynet::formats::AisCompare;
using skynet::formats::AisData;
using skynet::formats::AisFire;
using skynet::formats::AisFrameEvent;
using skynet::formats::AmmoType;
using skynet::formats::EnemyDeathPart;
using skynet::formats::EnemySegment;
using skynet::formats::AisOp;
using skynet::formats::AisOpKind;
using skynet::formats::AisPredicate;
using skynet::formats::EnemyType;
using skynet::formats::GameData;
using skynet::formats::MapEntity;
using skynet::formats::MapFile;
using skynet::formats::Model3D;
using skynet::Damage;
using skynet::DamageKind;
using skynet::enemies::AisBrain;
using skynet::enemies::AisSenses;
using skynet::enemies::Enemy;
using skynet::enemies::EnemyContext;
using skynet::enemies::RobotAi;
using skynet::enemies::RobotSnapshot;
using skynet::enemies::Wreckage;
using skynet::enemies::WreckPart;
using skynet::enemies::Difficulty;
using skynet::enemies::EnemyModelInfo;
using skynet::enemies::EnemyModels;
using skynet::enemies::EnemyPart;
using skynet::enemies::DifficultyLevel;
using skynet::behaviour::PathHost;
using skynet::behaviour::PathVehicle;
using skynet::behaviour::PathVehicleSnapshot;
using skynet::behaviour::PathVehicles;
using skynet::enemies::RobotAnim;
using skynet::enemies::RobotAnims;
using skynet::behaviour::TickWindow;

namespace {

bool near(float expected, float actual, float tolerance = 1e-5f) {
    return std::fabs(expected - actual) <= tolerance;
}

// Matrices built from the same angles in two places may differ by an ulp:
// sinf/cosf folded at compile time against the runtime libm.
bool near_mat(const retroeng::Mat4& expected, const retroeng::Mat4& actual) {
    for (int i = 0; i < 16; ++i) {
        if (!near(expected.m[i], actual.m[i])) {
            return false;
        }
    }
    return true;
}

/// A throw-away folder under the system temp directory, removed when the test
/// ends.
class TempDir {
public:
    TempDir() {
        static std::atomic<int> counter{0};
        const std::string base =
            std::filesystem::temp_directory_path().u8string();
        char suffix[128];
        std::snprintf(suffix, sizeof(suffix), "skynet-enemy-tests-%d-%d",
                      static_cast<int>(std::random_device{}() & 0x7fffffff),
                      counter.fetch_add(1));
        path_ = retroeng::path_join(base, suffix);
        retroeng::create_directories(path_);
    }

    ~TempDir() {
        std::error_code error;
        std::filesystem::remove_all(std::filesystem::u8path(path_), error);
    }

    TempDir(const TempDir&) = delete;
    TempDir& operator=(const TempDir&) = delete;

    const std::string& path() const { return path_; }

private:
    std::string path_;
};

void write_text(const std::string& path, const std::string& text) {
    retroeng::FileWriter writer(path);
    writer.write(text.data(), text.size());
    writer.close();
}

/// The mods' folder mounted as a VirtualFileSystem.
std::shared_ptr<retroeng::VirtualFileSystem> mount_folder(
    const std::string& dir) {
    auto mods = std::make_shared<retroeng::VirtualFileSystem>();
    mods->mount(std::make_shared<retroeng::FolderMount>(dir), 0, "mod");
    return mods;
}

/// Puts the mods back to none when the test ends.
class ModsGuard {
public:
    explicit ModsGuard(std::shared_ptr<retroeng::VirtualFileSystem> mods) {
        skynet::data::GameTables::set_mods(std::move(mods));
    }

    ~ModsGuard() { skynet::data::GameTables::set_mods(nullptr); }

    ModsGuard(const ModsGuard&) = delete;
    ModsGuard& operator=(const ModsGuard&) = delete;
};

void difficulty_defaults_test() {
    CHECK(Difficulty::dos(DifficultyLevel::Low) == Difficulty::low);
    CHECK(Difficulty::dos(DifficultyLevel::Medium) == Difficulty::medium);
    CHECK(Difficulty::dos(DifficultyLevel::High) == Difficulty::high);
    // An unknown level falls back to MEDIUM, as the switch's default does.
    CHECK(Difficulty::dos(static_cast<DifficultyLevel>(9)) ==
          Difficulty::medium);

    const auto table = Difficulty::dos_table();
    CHECK_EQ(std::string("difficulty"), table.table);
    CHECK_EQ(std::string("0x5c510"), table.address);
    CHECK_EQ(std::string("SKYNET.EXE v1.01"), table.source);
    CHECK_EQ(std::string("Difficulty"), table.tool);
    CHECK_EQ(static_cast<std::size_t>(3), table.rows.size());
    CHECK_EQ(std::string("low"), table.rows[0].level);
    CHECK_EQ(std::string("medium"), table.rows[1].level);
    CHECK_EQ(std::string("high"), table.rows[2].level);
    // The shortest float text, not the float's full expansion.
    CHECK_EQ(0.25, table.rows[0].enemy_fire);
    CHECK_EQ(1.5, table.rows[0].damage_to_enemy);
    CHECK_EQ(0.75, table.rows[0].damage_to_player);
    CHECK_EQ(0.024993896, table.rows[0].armour_regen);
    CHECK_EQ(0.625, table.rows[1].enemy_fire);
    CHECK_EQ(0.01499939, table.rows[1].armour_regen);
    CHECK_EQ(1.0, table.rows[2].enemy_fire);
    CHECK_EQ(0.012496948, table.rows[2].armour_regen);
}

void difficulty_level_test() {
    CHECK(Difficulty::of(DifficultyLevel::Low) == Difficulty::low);
    CHECK(Difficulty::of(DifficultyLevel::Medium) == Difficulty::medium);
    CHECK(Difficulty::of(DifficultyLevel::High) == Difficulty::high);

    CHECK_EQ(DifficultyLevel::Low, Difficulty::level_of(Difficulty::low));
    CHECK_EQ(DifficultyLevel::Medium,
             Difficulty::level_of(Difficulty::medium));
    CHECK_EQ(DifficultyLevel::High, Difficulty::level_of(Difficulty::high));

    // Values matching no level are treated as MEDIUM.
    CHECK_EQ(DifficultyLevel::Medium,
             Difficulty::level_of(Difficulty{2.0f, 3.0f, 4.0f, 5.0f}));
}

void difficulty_mods_test() {
    const TempDir root;
    const std::string dir = retroeng::path_join(root.path(), "tables");
    retroeng::create_directories(dir);
    write_text(
        retroeng::path_join(dir, "difficulty.json"),
        "{\"rows\":[{\"level\":\"medium\",\"enemyFire\":0.5,"
        "\"damageToEnemy\":1.0,\"damageToPlayer\":2.0,"
        "\"armourRegen\":0.02}]}");

    const ModsGuard guard(mount_folder(root.path()));
    CHECK(Difficulty::of(DifficultyLevel::Medium) ==
          (Difficulty{0.5f, 1.0f, 2.0f, 0.02f}));
    // The other rows are left as they were.
    CHECK(Difficulty::of(DifficultyLevel::Low) == Difficulty::low);
    CHECK(Difficulty::of(DifficultyLevel::High) == Difficulty::high);
}

void tick_window_cell_test() {
    CHECK_EQ(0, TickWindow::cell_of(0.0f));
    CHECK_EQ(0, TickWindow::cell_of(1023.0f));
    CHECK_EQ(1, TickWindow::cell_of(1024.0f));
    CHECK_EQ(-1, TickWindow::cell_of(-1.0f));
    CHECK_EQ(-1, TickWindow::cell_of(-1024.0f));
    CHECK_EQ(-2, TickWindow::cell_of(-1025.0f));

    // DOS Z is -port Z.
    CHECK_EQ(2, TickWindow::cell_x(retroeng::Vec3{2048.0f, 0.0f, 0.0f}));
    CHECK_EQ(2, TickWindow::cell_z(retroeng::Vec3{0.0f, 0.0f, -2048.0f}));
}

void tick_window_contains_test() {
    const retroeng::Vec3 player{5120.0f, 0.0f, -5120.0f};  // cells (5, 5)

    // The window is 5 x 5: cells 3..7 either way.
    CHECK(TickWindow::contains(player, player));
    CHECK(TickWindow::contains({3 * 1024.0f, 0.0f, -3 * 1024.0f}, player));
    CHECK(TickWindow::contains({7 * 1024.0f + 1023.0f, 0.0f,
                                -(7 * 1024.0f + 1023.0f)}, player));
    CHECK(TickWindow::contains({3 * 1024.0f, 0.0f, player.z}, player));

    // One cell further out is outside.
    CHECK(!TickWindow::contains({2 * 1024.0f + 1023.0f, 0.0f, player.z},
                                player));
    CHECK(!TickWindow::contains({player.x, 0.0f, -(8 * 1024.0f)}, player));
    CHECK(!TickWindow::contains({8 * 1024.0f, 0.0f, player.z}, player));
}

AisOp anim_op(std::uint32_t va, std::uint32_t anim_va) {
    AisOp op;
    op.va = va;
    op.kind = AisOpKind::Anim;
    op.anim_va = anim_va;
    return op;
}

AisOp end_op(std::uint32_t va) {
    AisOp op;
    op.va = va;
    op.kind = AisOpKind::End;
    return op;
}

AisAnimBlock block(std::uint32_t va, std::uint16_t flags) {
    AisAnimBlock value;
    value.va = va;
    value.flags = flags;
    value.type = 1;
    value.count = 1;
    value.raw_fps = 10;
    return value;
}

std::vector<std::string> names_of(const std::vector<RobotAnim>& anims) {
    std::vector<std::string> names;
    for (const RobotAnim& anim : anims) {
        names.push_back(anim.name);
    }
    return names;
}

const AisAnimBlock* find_block(const AisData& ais, std::uint32_t va) {
    const auto at = ais.anims().find(va);
    return at == ais.anims().end() ? nullptr : &at->second;
}

void robot_anims_roles_test() {
    std::vector<AisOp> ops;
    ops.push_back(anim_op(0x1000, 0x8000));  // a walker's loop -> walk
    ops.push_back(anim_op(0x1010, 0x8000));  // the same block again: once
    ops.push_back(anim_op(0x1020, 0x8010));  // loop
    ops.push_back(anim_op(0x1030, 0x8020));  // another loop -> loop 2
    ops.push_back(anim_op(0x1040, 0x8030));  // firing pose -> fire
    ops.push_back(end_op(0x1050));

    std::vector<AisAnimBlock> anims;
    anims.push_back(block(0x8000, AisAnimBlock::loop));
    anims.push_back(block(0x8010, AisAnimBlock::loop));
    anims.push_back(block(0x8020, AisAnimBlock::loop));
    anims.push_back(block(0x8030, AisAnimBlock::firing_pose |
                                     AisAnimBlock::loop));

    const AisData ais(AisData::v101(), {}, {}, ops, anims);
    EnemyType type;
    type.state = RobotAnims::walker_state;
    type.script_va = 0x1000;

    // A walker's every looping block is its walk cycle, numbered in order.
    const std::vector<RobotAnim> found = RobotAnims::of(ais, &type);
    CHECK_EQ((std::vector<std::string>{"walk 1", "walk 2", "walk 3", "fire"}),
             names_of(found));
    CHECK_EQ(static_cast<std::size_t>(4), found.size());

    // Any other state's loops are plain loops.
    type.state = 2;
    CHECK_EQ((std::vector<std::string>{"loop 1", "loop 2", "loop 3", "fire"}),
             names_of(RobotAnims::of(ais, &type)));
    if (found.size() == 4) {
        CHECK(find_block(ais, 0x8000) != nullptr);
        CHECK(found[0].block == *find_block(ais, 0x8000));
        CHECK_EQ(0x8010u, found[1].block.va);
        CHECK_EQ(0x8020u, found[2].block.va);
        CHECK_EQ(0x8030u, found[3].block.va);
    }
}

void robot_anims_branches_test() {
    std::vector<AisOp> ops;
    AisOp branch;
    branch.va = 0x2000;
    branch.kind = AisOpKind::If;
    branch.target = 0x2050;
    ops.push_back(branch);

    AisOp jump;
    jump.va = 0x2010;
    jump.kind = AisOpKind::Goto;
    jump.target = 0x2030;
    ops.push_back(jump);

    ops.push_back(anim_op(0x2030, 0x8100));  // one-shot -> once
    ops.push_back(anim_op(0x2040, 0x8110));  // unreachable
    ops.push_back(anim_op(0x2050, 0x8120));  // no flags -> pose
    ops.push_back(end_op(0x2060));

    std::vector<AisAnimBlock> anims;
    anims.push_back(block(0x8100, AisAnimBlock::one_shot));
    anims.push_back(block(0x8110, AisAnimBlock::loop));
    anims.push_back(block(0x8120, 0));

    const AisData ais(AisData::v101(), {}, {}, ops, anims);
    EnemyType type;
    type.state = 11;  // a path vehicle: a loop is not a walk
    type.script_va = 0x2000;

    // Breadth first from the IF: its target first, then the fall-through; the
    // ops after a Goto's target run on linearly.
    CHECK_EQ((std::vector<std::string>{"pose", "once", "loop"}),
             names_of(RobotAnims::of(ais, &type)));
}

void robot_anims_missing_test() {
    const AisData ais(AisData::v101(), {}, {}, {}, {});

    EnemyType type;
    type.state = 7;

    // No script at all.
    CHECK(RobotAnims::of(ais, &type).empty());
    CHECK(RobotAnims::of(ais, nullptr).empty());
    type.script_va = 0x1000;
    CHECK(RobotAnims::of(ais, &type).empty());
}

void robot_anims_role_of_test() {
    CHECK_EQ(std::string("fire"),
             RobotAnims::role_of(block(1, AisAnimBlock::firing_pose), 7));
    CHECK_EQ(std::string("walk"),
             RobotAnims::role_of(block(1, AisAnimBlock::loop),
                                 RobotAnims::walker_state));
    CHECK_EQ(std::string("loop"),
             RobotAnims::role_of(block(1, AisAnimBlock::loop), 2));
    CHECK_EQ(std::string("once"),
             RobotAnims::role_of(block(1, AisAnimBlock::one_shot), 7));
    CHECK_EQ(std::string("pose"), RobotAnims::role_of(block(1, 0), 7));
}

// ---- AisBrain ------------------------------------------------------------

constexpr std::uint32_t k_base = 0x50000;
constexpr std::uint32_t k_walk = 0x60000;
constexpr std::uint32_t k_shoot = 0x60100;

AisOp script_op(int index, AisOpKind kind, int a = 0, int b = 0, int c = 0,
                AisPredicate predicate = AisPredicate::Unknown,
                AisCompare compare = AisCompare::None, int target = -1,
                std::uint32_t anim = 0) {
    AisOp op;
    op.va = k_base + static_cast<std::uint32_t>(16 * index);
    op.kind = kind;
    op.a = a;
    op.b = b;
    op.c = c;
    op.predicate = predicate;
    op.compare = compare;
    op.target =
        target >= 0 ? k_base + static_cast<std::uint32_t>(16 * target) : 0;
    op.anim_va = anim;
    return op;
}

std::map<std::uint32_t, AisOp> script(std::initializer_list<AisOp> ops) {
    std::map<std::uint32_t, AisOp> table;
    for (const AisOp& op : ops) {
        table[op.va] = op;
    }
    return table;
}

std::map<std::uint32_t, AisAnimBlock> test_anims() {
    AisAnimBlock walk;
    walk.va = k_walk;
    walk.type = 1;
    walk.count = 4;
    walk.raw_fps = 10;
    walk.flags = AisAnimBlock::loop;
    walk.frames = {{6, 0}, {7, 0}, {8, 0}, {9, 1}};

    AisAnimBlock shoot;
    shoot.va = k_shoot;
    shoot.type = 1;
    shoot.count = 3;
    shoot.raw_fps = 10;
    shoot.flags = AisAnimBlock::one_shot | AisAnimBlock::firing_pose;
    shoot.frames = {{31, 0}, {32, 0}, {33, 1}};
    return {{k_walk, walk}, {k_shoot, shoot}};
}

AisSenses senses_of(bool see, float distance, int bearing = 0, int angle = 0,
                    bool blocked = false) {
    AisSenses senses;
    senses.see = see;
    senses.distance = distance;
    senses.bearing = bearing;
    senses.angle = angle;
    senses.blocked = blocked;
    return senses;
}

const AisSenses k_seen = senses_of(true, 500.0f);
const AisSenses k_unseen = senses_of(false, 5000.0f);

void ais_if_goto_sound_anim_test() {
    // 0: if see <= 0 goto 3   1: sound 7   2: anim walk   3: sound 9
    // 4: anim shoot   5: goto 0
    auto ops = script({
        script_op(0, AisOpKind::If, 0, 0, 0, AisPredicate::See,
                  AisCompare::Le, 3),
        script_op(1, AisOpKind::Sound, 7),
        script_op(2, AisOpKind::Anim, 0, 0, 0, AisPredicate::Unknown,
                  AisCompare::None, -1, k_walk),
        script_op(3, AisOpKind::Sound, 9),
        script_op(4, AisOpKind::Anim, 0, 0, 0, AisPredicate::Unknown,
                  AisCompare::None, -1, k_shoot),
        script_op(5, AisOpKind::Goto, 0, 0, 0, AisPredicate::Unknown,
                  AisCompare::None, 0),
    });
    auto anims = test_anims();
    AisBrain brain(ops, anims, k_base);

    brain.update(0.0f, k_unseen);
    CHECK_EQ(k_walk, brain.anim_va());
    CHECK_EQ(k_base + 48u, brain.pc());  // stopped after the ANIM
    CHECK_EQ(6, brain.frame());
    CHECK_EQ((std::vector<int>{7}), brain.sounds());
    CHECK(brain.looping());
    CHECK(!brain.firing_pose());

    brain.run_script(0.0f, k_seen);  // 3: sound 9, 4: anim shoot
    CHECK_EQ(k_shoot, brain.anim_va());
    CHECK(brain.firing_pose());
    CHECK_EQ(k_base + 80u, brain.pc());

    // 5: goto 0, see -> 3, sound, anim shoot again.
    brain.run_script(0.0f, k_seen);
    CHECK_EQ(k_base + 80u, brain.pc());
}

void ais_wait_and_freeze_test() {
    auto ops = script({
        script_op(0, AisOpKind::Anim, 0, 0, 0, AisPredicate::Unknown,
                  AisCompare::None, -1, k_walk),
        script_op(1, AisOpKind::Wait, 70, 0, 1),
        script_op(2, AisOpKind::Set, 56, 5),
        script_op(3, AisOpKind::Goto, 0, 0, 0, AisPredicate::Unknown,
                  AisCompare::None, 3),
    });
    auto anims = test_anims();
    AisBrain brain(ops, anims, k_base);

    brain.update(0.0f, k_unseen);  // anim
    brain.update(0.0f, k_unseen);  // wait 1 s, frozen
    CHECK(brain.freeze_anim());
    CHECK(near(1.0f, brain.wait_left(), 1e-3f));
    const int frame = brain.frame();
    for (int i = 0; i < 30; ++i) {
        brain.update(1.0f / 35.0f, k_unseen);  // 0.86 s: still waiting
    }
    CHECK_EQ(frame, brain.frame());
    CHECK(!brain.has_var(56));

    for (int i = 0; i < 10; ++i) {
        brain.update(1.0f / 35.0f, k_unseen);
    }
    CHECK(!brain.freeze_anim());
    CHECK_EQ(5, brain.var(56, 0));
}

void ais_set_add_setfn_test() {
    auto ops = script({
        script_op(0, AisOpKind::Set, 48, 100),
        script_op(1, AisOpKind::Add, 48, -30),
        script_op(2, AisOpKind::SetFn, 44, 0, 0, AisPredicate::AngleToPlayer),
        script_op(3, AisOpKind::SetFn, 40, 0, 0, AisPredicate::Random),
    });
    auto anims = test_anims();
    AisBrain brain(ops, anims, k_base);

    AisSenses senses = senses_of(true, 100.0f, 0, 1500);
    senses.rand = 321;
    brain.run_script(0.0f, senses);
    CHECK_EQ(100, brain.var(48, 0));
    CHECK(!brain.has_var(44));
    brain.run_script(0.0f, senses);
    CHECK_EQ(70, brain.var(48, 0));
    brain.run_script(0.0f, senses);
    CHECK_EQ(1500, brain.var(44, 0));
    brain.run_script(0.0f, senses);
    CHECK_EQ(321, brain.var(40, 0));
    // Walking off the end: the script is over.
    brain.run_script(0.0f, senses);
    CHECK(!brain.has_script());
}

void ais_if_compare_test() {
    struct Case {
        AisCompare compare;
        int distance;
        int b;
        bool jumps;
    };
    const Case cases[] = {
        {AisCompare::Le, 500, 500, true},
        {AisCompare::Le, 501, 500, false},
        {AisCompare::Lt, 500, 500, false},
        {AisCompare::Lt, 499, 500, true},
        {AisCompare::Gt, 501, 500, true},
        {AisCompare::Gt, 500, 500, false},
        {AisCompare::Eq0, 0, 99, true},
        {AisCompare::Ne0, 5, 99, true},
        {AisCompare::Ne0, 0, 99, false},
    };
    for (const Case& item : cases) {
        auto ops = script({
            script_op(0, AisOpKind::If, 0, item.b, 0, AisPredicate::Distance,
                      item.compare, 2),
            script_op(1, AisOpKind::Set, 1, 1),
            script_op(2, AisOpKind::Set, 2, 2),
        });
        auto anims = test_anims();
        AisBrain brain(ops, anims, k_base);
        brain.run_script(
            0.0f, senses_of(true, static_cast<float>(item.distance)));
        CHECK_EQ(item.jumps, brain.has_var(2));
        CHECK_EQ(!item.jumps, brain.has_var(1));
    }
}

void ais_predicates_test() {
    auto ops = script({script_op(0, AisOpKind::End)});
    auto anims = test_anims();
    AisBrain brain(ops, anims, k_base);

    AisSenses senses = senses_of(false, 12.7f, 1800, 77, true);
    senses.rand = 5;
    CHECK_EQ(1, brain.predicate(AisPredicate::See, 0, senses));
    AisSenses seeing = senses;
    seeing.see = true;
    CHECK_EQ(0, brain.predicate(AisPredicate::See, 0, seeing));
    CHECK_EQ(12, brain.predicate(AisPredicate::Distance, 0, senses));
    CHECK_EQ(1800, brain.predicate(AisPredicate::Bearing, 0, senses));
    CHECK_EQ(248, brain.predicate(AisPredicate::BearingAbs, 0, senses));
    CHECK_EQ(77, brain.predicate(AisPredicate::AngleToPlayer, 0, senses));
    CHECK_EQ(AisBrain::flag_blocked,
             brain.predicate(AisPredicate::Flags, 0x1000, senses));
    AisSenses free = senses;
    free.blocked = false;
    CHECK_EQ(0, brain.predicate(AisPredicate::Flags, 0x1000, free));
    CHECK_EQ(5, brain.predicate(AisPredicate::Random, 0, senses));
}

void ais_animation_frames_test() {
    auto ops = script({
        script_op(0, AisOpKind::Anim, 0, 0, 0, AisPredicate::Unknown,
                  AisCompare::None, -1, k_walk),
        script_op(1, AisOpKind::Wait, 100000),
    });
    auto anims = test_anims();
    std::vector<AisFrameEvent> events = {{8, 42}};
    AisBrain brain(ops, anims, k_base, 7, &events);

    brain.update(0.0f, k_unseen);
    std::vector<int> frames = {brain.frame()};
    std::vector<int> sounds;
    for (int i = 0; i < 10; ++i) {
        brain.update(0.1001f, k_unseen);  // 10 fps: one frame per step
        frames.push_back(brain.frame());
        sounds.insert(sounds.end(), brain.sounds().begin(),
                      brain.sounds().end());
    }
    CHECK_EQ((std::vector<int>{6, 7, 8, 9, 6, 7, 8, 9, 6, 7, 8}), frames);
    CHECK_EQ((std::vector<int>{42, 42, 42}), sounds);  // frame 8 every time

    brain.play_anim(k_shoot);
    for (int i = 0; i < 6; ++i) {
        brain.update(0.1f, k_unseen);
    }
    CHECK_EQ(33, brain.frame());
    CHECK(brain.one_shot_done());
    CHECK_EQ(AisBrain::anim_done,
             brain.predicate(AisPredicate::AnimFlags, AisBrain::anim_done,
                             AisSenses::none()));
}

void ais_loop_not_restarted_test() {
    auto ops = script({script_op(0, AisOpKind::End)});
    auto anims = test_anims();
    AisBrain brain(ops, anims, k_base);

    brain.play_anim(k_walk);
    brain.update(0.25f, k_unseen);
    const int frame = brain.frame();
    CHECK(frame != 6);
    brain.play_anim(k_walk);
    CHECK_EQ(frame, brain.frame());

    brain.play_anim(k_shoot);
    brain.update(0.15f, k_unseen);
    brain.play_anim(k_shoot);  // a one-shot restarts
    CHECK_EQ(31, brain.frame());
}

void ais_script_rate_test() {
    auto ops = script({
        script_op(0, AisOpKind::Add, 4, 1),
        script_op(1, AisOpKind::Goto, 0, 0, 0, AisPredicate::Unknown,
                  AisCompare::None, 0),
    });
    auto anims = test_anims();
    AisBrain brain(ops, anims, k_base);
    for (int i = 0; i < 70; ++i) {
        brain.update(1.0f / 70.0f, k_unseen);  // one second
    }
    // ADD ends the tick, GOTO runs on: 12 evaluations a second.
    const int value = brain.var(4, 0);
    CHECK((value >= 11 && value <= 12));
}

// ---- EnemyModels ---------------------------------------------------------

/// Two frames of three vertices each (a face keeps the parser happy); frame 1
/// sits two units lower.
std::vector<std::uint8_t> two_frame_model() {
    Bytes bytes;
    bytes.ascii("v2.6")
        .u32(3)
        .u32(1)
        .u32(0)
        .u32(2)
        .u32(0x40)
        .zeros(0x30 - 0x18)
        .u32(0x60)
        .u32(0)
        .u32(0)
        .u32(0xA8);
    bytes.u32(0x60).u32(0).u32(0).u16(0).u16(0);
    bytes.u32(0x84).u32(0).u32(0).u16(0).u16(0);
    // Frame 0.
    bytes.u32(0).u32(0).u32(0);
    bytes.u32(256).u32(0).u32(0);
    bytes.u32(0).u32(256).u32(0);
    // Frame 1.
    bytes.u32(0).u32(512).u32(0);
    bytes.u32(256).u32(512).u32(0);
    bytes.u32(0).u32(768).u32(0);
    // One triangle.
    bytes.u8(3).u8(0).u16(0).u32(0);
    bytes.u32(0).u16(0).u16(0);
    bytes.u32(12).u16(0).u16(0);
    bytes.u32(24).u16(0).u16(0);
    return bytes.data();
}

void write_bytes_file(const std::string& path,
                      const std::vector<std::uint8_t>& bytes) {
    retroeng::FileWriter writer(path);
    if (!bytes.empty()) {
        writer.write(bytes.data(), bytes.size());
    }
    writer.close();
}

/// A BSA archive of unencrypted entries (u16 count, data, 18-byte TOC).
std::vector<std::uint8_t> make_packed_archive(
    const std::vector<std::pair<std::string, std::vector<std::uint8_t>>>&
        entries) {
    Bytes bytes;
    bytes.u16(static_cast<int>(entries.size()));
    for (const auto& entry : entries) {
        bytes.raw(entry.second.data(), entry.second.size());
    }
    for (const auto& entry : entries) {
        std::string name = entry.first;
        name.resize(13, '\0');
        bytes.raw(reinterpret_cast<const std::uint8_t*>(name.data()), 13);
        bytes.u8(0);
        bytes.u32(static_cast<std::uint32_t>(entry.second.size()));
    }
    return bytes.data();
}

void enemy_models_describe_test() {
    const std::optional<Model3D> model = Model3D::parse(two_frame_model());
    CHECK(model.has_value());
    if (!model) {
        return;
    }

    const EnemyModelInfo info = EnemyModels::describe(
        "robot.3d", std::make_shared<Model3D>(*model));
    CHECK_EQ(std::string("robot.3d"), info.file);
    CHECK_EQ(2, info.frames);
    CHECK(near(-3.0f, info.foot_y));  // the lowest living vertex
    CHECK_EQ(static_cast<std::size_t>(2), info.tips.size());
    CHECK(info.tips[0] == (retroeng::Vec3{1.0f, 0.0f, 0.0f}));
    CHECK(info.tips[1] == (retroeng::Vec3{0.0f, -3.0f, 0.0f}));
    // Bounds cover frame 0 only.
    CHECK(info.bounds.min == (retroeng::Vec3{0.0f, -1.0f, 0.0f}));
    CHECK(info.bounds.max == (retroeng::Vec3{1.0f, 0.0f, 0.0f}));
}

void enemy_models_lookup_test() {
    const TempDir root;
    const std::vector<std::pair<std::string, std::vector<std::uint8_t>>> enms =
        {{"ROBOT.3D", two_frame_model()}};
    const std::vector<std::pair<std::string, std::vector<std::uint8_t>>> objs =
        {{"OTHER.3D", two_frame_model()}};
    write_bytes_file(retroeng::path_join(root.path(), "MDMDMAP2.BSA"), {});
    write_bytes_file(retroeng::path_join(root.path(), "MDMDENMS.BSA"),
                     make_packed_archive(enms));
    write_bytes_file(retroeng::path_join(root.path(), "MDMDOBJS.BSA"),
                     make_packed_archive(objs));
    const std::unique_ptr<GameData> data = GameData::open(root.path());
    CHECK(data != nullptr);
    if (!data) {
        return;
    }

    EnemyModels models(data.get());
    const EnemyModelInfo* robot = models.get("ROBOT.3D");
    CHECK(robot != nullptr);
    if (robot) {
        CHECK_EQ(std::string("ROBOT.3D"), robot->file);
        CHECK_EQ(2, robot->frames);
    }
    // The cache is case-insensitive: the same model, not a second parse.
    CHECK(models.get("robot.3d") == robot);

    // The other archive is the fallback.
    CHECK(models.get("OTHER.3D") != nullptr);
    // Missing models are remembered as missing.
    CHECK(models.get("NOPE.3D") == nullptr);
    CHECK(models.get("nope.3d") == nullptr);

    // A look renames the DOS model and is cached by the look's name.
    const EnemyModelInfo* looked = models.get("ROBOT.3D", "ModBot");
    CHECK(looked != nullptr);
    if (looked && robot) {
        CHECK_EQ(std::string("ModBot"), looked->file);
        CHECK(looked->model == robot->model);
    }
    CHECK(models.get("ROBOT.3D", "modbot") == looked);

    // Without data, nothing is found.
    EnemyModels empty(nullptr);
    CHECK(empty.get("ROBOT.3D") == nullptr);
}

// ---- EnemyPart -----------------------------------------------------------

void enemy_part_local_and_forward_test() {
    EnemyType turret_type;
    turret_type.state = 2;
    turret_type.fire = AisFire{1, 2, 3, 4, 5, 6, 7, 8};
    EnemyModelInfo model;

    const retroeng::Vec3 offset{10.0f, 20.0f, 30.0f};
    const float yaw = 0.5f;
    const float pitch = -0.25f;
    const float roll = 0.125f;
    EnemyPart part(7, &turret_type, &model, nullptr, offset, yaw, pitch, roll);

    CHECK_EQ(7, part.type_index);
    CHECK(part.is_turret());
    CHECK(!part.is_machine());
    CHECK(part.fire() != nullptr);
    CHECK_EQ(1, part.fire()->muzzle_x);
    CHECK_EQ(2, part.state());
    CHECK(near(yaw, part.rest_yaw));
    CHECK(near(pitch, part.rest_pitch));
    CHECK(near(roll, part.roll));
    CHECK(near(yaw, part.yaw));
    CHECK(near(pitch, part.pitch));

    const retroeng::Mat4 expected =
        retroeng::Mat4::create_rotation_y(yaw) *
        retroeng::Mat4::create_rotation_x(pitch) *
        retroeng::Mat4::create_rotation_z(-roll) *
        retroeng::Mat4::create_translation(offset);
    CHECK(near_mat(expected, part.local()));

    // The forward is the world's -Z, normalised.
    CHECK(part.forward() == (retroeng::Vec3{0.0f, 0.0f, -1.0f}));
    part.world = retroeng::Mat4::create_scale(5.0f);
    CHECK(part.forward() == (retroeng::Vec3{0.0f, 0.0f, -1.0f}));
}

void enemy_part_walk_test() {
    EnemyType machine_type;
    machine_type.state = 10;
    EnemyPart root(0, nullptr, nullptr, nullptr, {}, 0.0f, 0.0f, 0.0f);
    CHECK(!root.is_turret());
    CHECK(!root.is_machine());
    CHECK_EQ(0, root.state());

    EnemyPart* machine = root.add(std::make_unique<EnemyPart>(
        1, &machine_type, nullptr, &root, retroeng::Vec3{}, 0.0f, 0.0f,
        0.0f));
    EnemyPart* claw = machine->add(std::make_unique<EnemyPart>(
        2, nullptr, nullptr, machine, retroeng::Vec3{}, 0.0f, 0.0f, 0.0f));
    CHECK(machine->is_machine());
    CHECK_EQ(static_cast<std::size_t>(1), root.children.size());
    CHECK_EQ(static_cast<std::size_t>(1), machine->children.size());
    CHECK(claw->parent == machine);

    const std::vector<EnemyPart*> parts = root.walk();
    CHECK_EQ(static_cast<std::size_t>(3), parts.size());
    if (parts.size() == 3) {
        CHECK(parts[0] == &root);
        CHECK(parts[1] == machine);
        CHECK(parts[2] == claw);
    }

    // A turret is state 2 or 8; no type means no fire either.
    EnemyType head;
    head.state = 8;
    EnemyPart turret(3, &head, nullptr, nullptr, {}, 0.0f, 0.0f, 0.0f);
    CHECK(turret.is_turret());
    CHECK(turret.fire() == nullptr);
}

// ---- PathVehicle ---------------------------------------------------------

/// An empty 1x1 map with the test's entities put in place of its own.
std::optional<MapFile> path_map(const std::vector<MapEntity>& entities) {
    Bytes bytes;
    bytes.u32(0).u32(1).u32(1).u32(MapFile::grid_offset).u32(0xFFFFFFFF);
    bytes.ascii("TEST").zeros(MapFile::name_length - 4);
    bytes.pad_to(MapFile::defaults_head_offset).u32(0).zeros(4).u32(0);
    bytes.pad_to(MapFile::grid_offset).u32(0);
    const std::optional<MapFile> parsed = MapFile::parse(bytes);
    if (!parsed) {
        return std::nullopt;
    }
    return parsed->with(entities);
}

/// A variant-1 actor record: its own link is the head of its path.
MapEntity path_actor(int offset, int x, int y, int z, int link,
                     bool convoy = false) {
    MapEntity e;
    e.file_offset = offset;
    e.x = x;
    e.y = y;
    e.z = z;
    e.flags = 0x41;  // variant 1, actor
    e.link_next = link;
    e.enemy_type = 3;
    e.convoy = convoy;
    e.state_byte = 1;
    return e;
}

/// A variant-3 placement marker with its state bit up.
MapEntity path_marker(int offset, int x, int y, int z, int type,
                      int link = 0) {
    MapEntity e;
    e.file_offset = offset;
    e.x = x;
    e.y = y;
    e.z = z;
    e.flags = 3;  // variant 3
    e.sprite_index = (MapFile::marker_bank << 7) | type;
    e.marker_type = type;
    e.link_next = link;
    e.state_byte = 1;
    return e;
}

/// A variant-1 mesh that is not a marker: the end of a path.
MapEntity path_end(int offset, int x, int y, int z) {
    MapEntity e;
    e.file_offset = offset;
    e.x = x;
    e.y = y;
    e.z = z;
    e.flags = 1;  // variant 1, not an actor
    e.state_byte = 1;
    return e;
}

/// A level behaviour's enable bits and links over a test map.
class TestPathHost : public PathHost {
public:
    explicit TestPathHost(const MapFile& map) : map_(map) {
        for (const MapEntity& e : map.entities()) {
            state_[e.file_offset] = e.state_byte;
            link_[e.file_offset] = e.link_next;
        }
    }

    const MapFile& map() const override { return map_; }

    bool enabled(int offset) const override {
        const auto it = state_.find(offset);
        return it != state_.end() && (it->second & 1) != 0;
    }

    int link(int offset) const override {
        const auto it = link_.find(offset);
        return it == link_.end() ? 0 : it->second;
    }

    void clear_enable_of(int offset) override {
        const auto it = state_.find(offset);
        if (it != state_.end()) {
            it->second &= ~1;
        }
    }

    void path_ended(int vehicle, int last, int end) override {
        ended.push_back({vehicle, last, end});
        link_[last] = 0;
    }

    void set_enabled(int offset, bool on) {
        int& state = state_[offset];
        state = on ? (state | 1) : (state & ~1);
    }

    struct Ended {
        int vehicle;
        int last;
        int end;
    };
    std::vector<Ended> ended;

private:
    const MapFile& map_;
    std::map<int, int> state_;
    std::map<int, int> link_;
};

void path_vehicle_pickup_test() {
    const auto map = path_map({path_actor(0x1000, 0, -16, 0, 0x2000),
                               path_marker(0x2000, 1000, 0, 0, 2),
                               path_end(0x3000, 2000, 0, 0)});
    CHECK(map.has_value());
    if (!map) {
        return;
    }
    TestPathHost host(*map);
    const MapEntity* actor = map->try_get_entity_at(0x1000);
    CHECK(actor != nullptr);
    if (actor == nullptr) {
        return;
    }

    PathVehicle v(host, *actor);
    CHECK_EQ(0x1000, v.id());
    CHECK_EQ(0x2000, v.head());
    CHECK_EQ(3, v.vehicle_type());
    CHECK(!v.convoy());
    CHECK(near(0.0f, v.position().x));
    CHECK_EQ(0, v.target());

    const retroeng::Vec3 player{};
    v.tick(0.1f, player);
    CHECK_EQ(0x2000, v.target());
    CHECK(near(312.5f, v.target_speed()));
    CHECK(near(16.0f, v.speed()));
    // The first drive moves at the speed it started with (zero).
    CHECK(near(0.0f, v.position().x));
    CHECK(near(-0.0392699f, v.yaw(), 1e-4f));

    v.tick(0.1f, player);
    CHECK(near(32.0f, v.speed()));
    CHECK(near(1.6f, v.position().x));
}

void path_vehicle_drive_end_test() {
    const auto map = path_map({path_actor(0x1000, 0, -16, 0, 0x2000),
                               path_marker(0x2000, 1000, 0, 0, 2, 0x3000),
                               path_end(0x3000, 2000, 0, 0)});
    CHECK(map.has_value());
    if (!map) {
        return;
    }
    TestPathHost host(*map);
    const MapEntity* actor = map->try_get_entity_at(0x1000);
    CHECK(actor != nullptr);
    if (actor == nullptr) {
        return;
    }

    PathVehicle v(host, *actor);
    const retroeng::Vec3 player{};
    for (int i = 0; i < 600 && !v.finished(); ++i) {
        v.tick(1.0f / 60.0f, player);
    }

    CHECK(v.finished());
    CHECK_EQ(static_cast<std::size_t>(1), host.ended.size());
    if (!host.ended.empty()) {
        CHECK_EQ(0x1000, host.ended[0].vehicle);
        CHECK_EQ(0x2000, host.ended[0].last);
        CHECK_EQ(0x3000, host.ended[0].end);
    }
    CHECK_EQ(0, host.link(0x2000));
    CHECK(near(0.0f, v.target_speed()));
    const retroeng::Vec3 marker{1000.0f, 0.0f, 0.0f};
    CHECK((v.position() - marker).length() <= 80.0f + 1e-3f);
}

void path_vehicle_stop_test() {
    const auto map = path_map({path_actor(0x1000, 0, -16, 0, 0x2000),
                               path_marker(0x2000, 1000, 0, 0, 2, 0x3000),
                               path_marker(0x3000, 2000, 0, 0, 2)});
    CHECK(map.has_value());
    if (!map) {
        return;
    }
    TestPathHost host(*map);
    host.set_enabled(0x2000, false);
    const MapEntity* actor = map->try_get_entity_at(0x1000);
    CHECK(actor != nullptr);
    if (actor == nullptr) {
        return;
    }

    PathVehicle v(host, *actor);
    const retroeng::Vec3 player{};
    // The path is picked up at its head without looking at the bit.
    v.tick(0.1f, player);
    CHECK_EQ(0x2000, v.target());
    CHECK(near(16.0f, v.speed()));

    // Now the bit is down: brake, and clear the bit down the whole chain.
    v.tick(0.1f, player);
    CHECK(!host.enabled(0x2000));
    CHECK(!host.enabled(0x3000));
    CHECK(near(0.0f, v.target_speed()));
    CHECK(near(0.0f, v.speed()));
    CHECK(near(1.6f, v.position().x));
}

void path_vehicle_loop_test() {
    const auto map = path_map({path_actor(0x1000, 0, -16, 0, 0x2000),
                               path_marker(0x2000, 0, 0, 0, 2, 0x3000),
                               path_marker(0x3000, 500, 0, 0, 105)});
    CHECK(map.has_value());
    if (!map) {
        return;
    }
    TestPathHost host(*map);
    const MapEntity* actor = map->try_get_entity_at(0x1000);
    CHECK(actor != nullptr);
    if (actor == nullptr) {
        return;
    }

    PathVehicle v(host, *actor);
    const retroeng::Vec3 player{};
    v.tick(1.0f / 60.0f, player);
    CHECK_EQ(0x2000, v.target());

    // At the head, the next marker is type 105: back to the head.
    v.tick(1.0f / 60.0f, player);
    CHECK(!v.finished());
    CHECK_EQ(0x2000, v.target());
    CHECK(near(0.0f, v.target_speed()));
    CHECK(near(0.0f, v.speed()));
    CHECK(host.ended.empty());
}

void path_vehicle_drive_seconds_test() {
    const auto far_map = path_map({path_actor(0x1000, 0, -16, 0, 0x2000),
                                   path_marker(0x2000, 1000000, 0, 0, 2)});
    CHECK(far_map.has_value());
    if (far_map) {
        TestPathHost host(*far_map);
        const MapEntity* actor = far_map->try_get_entity_at(0x1000);
        CHECK(actor != nullptr);
        if (actor != nullptr) {
            PathVehicle v(host, *actor);
            // Cannot reach a million units in ten seconds at the path speed.
            CHECK(near(10.0f, v.drive_seconds(1.0f / 60.0f, 10.0f)));
        }
    }

    const auto loop_map = path_map({path_actor(0x1000, 0, -16, 0, 0x2000),
                                    path_marker(0x2000, 0, 0, 0, 2, 0x3000),
                                    path_marker(0x3000, 500, 0, 0, 105)});
    CHECK(loop_map.has_value());
    if (loop_map) {
        TestPathHost host(*loop_map);
        const MapEntity* actor = loop_map->try_get_entity_at(0x1000);
        CHECK(actor != nullptr);
        if (actor != nullptr) {
            PathVehicle v(host, *actor);
            // Standing on the head, with a loop marker next: no time at all.
            CHECK(near(0.0f, v.drive_seconds()));
        }
    }
}

void path_vehicle_window_test() {
    const auto map = path_map({path_actor(0x1000, 0, -16, 0, 0x2000),
                               path_marker(0x2000, 1000, 0, 0, 2)});
    CHECK(map.has_value());
    if (!map) {
        return;
    }
    TestPathHost host(*map);
    const MapEntity* actor = map->try_get_entity_at(0x1000);
    CHECK(actor != nullptr);
    if (actor == nullptr) {
        return;
    }

    PathVehicle v(host, *actor);
    const retroeng::Vec3 near_player{};
    const retroeng::Vec3 far_player{10000.0f, 0.0f, 0.0f};
    CHECK(v.in_window(near_player));
    CHECK(!v.in_window(far_player));
    CHECK_EQ(1, v.ticks_from(near_player));
    CHECK_EQ(0, v.ticks_from(far_player));

    const retroeng::Vec3 before = v.position();
    v.tick(1.0f / 60.0f, far_player);
    CHECK(v.position() == before);
    CHECK_EQ(0, v.target());

    // A convoy machine in the window joins the always-active list and then
    // ticks twice while the player is near.
    const MapEntity convoy_actor = path_actor(0x4000, 0, -16, 0, 0x7000, true);
    PathVehicle convoy(host, convoy_actor);
    CHECK(convoy.convoy());
    CHECK_EQ(1, convoy.ticks_from(near_player));
    convoy.tick(1.0f / 60.0f, near_player);
    CHECK(convoy.started());
    CHECK_EQ(2, convoy.ticks_from(near_player));
}

void path_vehicle_stand_at_test() {
    const auto map = path_map({path_actor(0x1000, 0, -16, 0, 0x2000),
                               path_marker(0x2000, 1000, 0, 0, 2)});
    CHECK(map.has_value());
    if (!map) {
        return;
    }
    TestPathHost host(*map);
    const MapEntity* actor = map->try_get_entity_at(0x1000);
    CHECK(actor != nullptr);
    if (actor == nullptr) {
        return;
    }

    PathVehicle v(host, *actor);
    CHECK(v.position() == v.spawn());
    v.stand_at(retroeng::Vec3{0.0f, -20.0f, 0.0f});
    CHECK(v.position() == (retroeng::Vec3{0.0f, -20.0f, 0.0f}));
    CHECK(v.spawn() == (retroeng::Vec3{0.0f, -20.0f, 0.0f}));

    // Once the path is picked up the machine stays where it is.
    v.tick(0.1f, retroeng::Vec3{});
    CHECK_EQ(0x2000, v.target());
    const retroeng::Vec3 at = v.position();
    v.stand_at(retroeng::Vec3{5.0f, -30.0f, 5.0f});
    CHECK(v.position() == at);
    CHECK(v.spawn() == (retroeng::Vec3{5.0f, -30.0f, 5.0f}));
}

void path_vehicle_snapshot_test() {
    const auto map = path_map({path_actor(0x1000, 0, -16, 0, 0x2000),
                               path_marker(0x2000, 1000, 0, 0, 2)});
    CHECK(map.has_value());
    if (!map) {
        return;
    }
    TestPathHost host(*map);
    const MapEntity* actor = map->try_get_entity_at(0x1000);
    CHECK(actor != nullptr);
    if (actor == nullptr) {
        return;
    }

    PathVehicle v(host, *actor);
    CHECK_EQ(std::string("@01000 type 3 head 02000 target 00000 speed 0/0"),
             v.to_string());

    const retroeng::Vec3 player{};
    for (int i = 0; i < 10; ++i) {
        v.tick(1.0f / 60.0f, player);
    }
    const PathVehicleSnapshot saved = v.snapshot();
    CHECK_EQ(0x1000, saved.id);
    CHECK_EQ(0x2000, saved.target);

    for (int i = 0; i < 5; ++i) {
        v.tick(1.0f / 60.0f, player);
    }
    v.restore(saved);
    CHECK(v.snapshot() == saved);

    v.reset();
    CHECK(v.position() == v.spawn());
    CHECK_EQ(0, v.target());
    CHECK(near(0.0f, v.speed()));
    CHECK(near(0.0f, v.target_speed()));
    CHECK(!v.started());
    CHECK(!v.finished());
}

void path_vehicles_manager_test() {
    const auto map = path_map({path_actor(0x1000, 0, -16, 0, 0x2000),
                               path_marker(0x2000, 1000, 0, 0, 2),
                               path_actor(0x4000, 0, -16, 0, 0x7000),
                               path_end(0x5000, 0, 0, 0),
                               path_marker(0x7000, 0, 0, 1000, 2)});
    CHECK(map.has_value());
    if (!map) {
        return;
    }
    TestPathHost host(*map);
    std::vector<const MapEntity*> markers;
    for (const MapEntity& e : map->entities()) {
        markers.push_back(&e);
    }

    PathVehicles vehicles(host, markers);
    CHECK_EQ(2, vehicles.count());
    CHECK(vehicles.get(0x5000) == nullptr);
    CHECK(vehicles.get(0x1000) != nullptr);

    retroeng::Vec3 position{1.0f, 2.0f, 3.0f};
    float yaw = 1.0f;
    CHECK(vehicles.try_get_pose(0x1000, position, yaw));
    CHECK(position == (retroeng::Vec3{0.0f, 0.0f, 0.0f}));
    CHECK(near(0.0f, yaw));
    CHECK(!vehicles.try_get_pose(0x5000, position, yaw));
    CHECK(position == (retroeng::Vec3{0.0f, 0.0f, 0.0f}));
    CHECK(near(0.0f, yaw));

    retroeng::StateHash before;
    vehicles.hash_into(before);
    vehicles.tick(0.1f, retroeng::Vec3{});
    retroeng::StateHash after;
    vehicles.hash_into(after);
    CHECK(before.value() != after.value());

    const std::vector<PathVehicleSnapshot> shots = vehicles.snapshot();
    CHECK_EQ(static_cast<std::size_t>(2), shots.size());
    if (shots.size() == 2) {
        CHECK_EQ(0x1000, shots[0].id);
        CHECK_EQ(0x4000, shots[1].id);
        CHECK_EQ(0x2000, shots[0].target);
    }

    vehicles.kill(0x1000);
    PathVehicle* v = vehicles.get(0x1000);
    CHECK((v != nullptr && v->dead()));
    if (v != nullptr) {
        PathVehicleSnapshot revived = v->snapshot();
        revived.dead = false;
        revived.target = 0x2000;
        PathVehicleSnapshot unknown;
        unknown.id = 0x7777;
        vehicles.restore({revived, unknown});
        CHECK(!v->dead());
        CHECK_EQ(0x2000, v->target());
    }
}

// ---- Enemy and Wreckage --------------------------------------------------

using retroeng::physics::Box;
using retroeng::physics::CollisionWorld;
using retroeng::physics::Hit;
using retroeng::physics::TriangleSource;
using retroeng::physics::Triangle;

/// A flat floor at `y`, endless for the tests (two triangles).
class FloorSource final : public TriangleSource {
public:
    explicit FloorSource(float y) : y_(y) {}

    Box bounds() const override {
        return Box{{-1e5f, y_, -1e5f}, {1e5f, y_, 1e5f}};
    }

    void gather(const Box& box, std::vector<Triangle>& into) const override {
        if (box.max.y < y_ || box.min.y > y_) {
            return;
        }
        const float e = 1e5f;
        into.push_back(
            {{-e, y_, -e}, {e, y_, e}, {e, y_, -e}, -1});
        into.push_back(
            {{-e, y_, -e}, {-e, y_, e}, {e, y_, e}, -1});
    }

private:
    float y_;
};

/// A wall in the plane z = `z`, endless for the tests.
class WallSource final : public TriangleSource {
public:
    explicit WallSource(float z) : z_(z) {}

    Box bounds() const override {
        return Box{{-1e5f, -1e5f, z_}, {1e5f, 1e5f, z_}};
    }

    void gather(const Box& box, std::vector<Triangle>& into) const override {
        if (box.min.z > z_ || box.max.z < z_) {
            return;
        }
        const float e = 1e5f;
        into.push_back({{-e, -e, z_}, {e, e, z_}, {e, -e, z_}, -1});
        into.push_back({{-e, -e, z_}, {-e, e, z_}, {e, e, z_}, -1});
    }

private:
    float z_;
};

EnemyType test_enemy_type(int index, const std::string& name, int state,
                          int hit_points) {
    EnemyType type;
    type.index = index;
    type.name = name;
    type.model_file = name + ".3d";
    type.state = state;
    type.hit_points = hit_points;
    return type;
}

AisData test_ais(std::vector<EnemyType> types) {
    return AisData(AisData::v101(), std::move(types),
                   std::vector<AmmoType>{}, std::vector<AisOp>{},
                   std::vector<AisAnimBlock>{});
}

/// What a robot did, as its level would hear it.
struct EnemyEventLog {
    struct Hurt {
        float points = 0.0f;
        DamageKind kind = DamageKind::Direct;
        retroeng::Vec3 at;
    };

    struct Shot {
        int ammo = 0;
        retroeng::Vec3 muzzle;
        retroeng::Vec3 dir;
        float speed = 0.0f;
    };

    struct Act {
        int act = 0;
        int marker = -1;
    };

    std::vector<int> sounds;
    std::vector<retroeng::Vec3> hit_sounds;
    std::vector<Hurt> hurts;
    std::vector<Shot> shots;
    std::vector<Act> acts;
    std::vector<bool> traps;
    int destroyed = 0;
};

/// The level's robot set, reduced to what one robot uses.
class TestEnemyContext final : public EnemyContext {
public:
    explicit TestEnemyContext(AisData ais)
        : ais_(std::move(ais)), models_(nullptr) {}

    const AisData& ais() const override { return ais_; }
    EnemyModels& models() override { return models_; }
    CollisionWorld& world() override { return world_; }
    retroeng::SimRandom& rng() override { return rng_; }
    const Difficulty& difficulty() const override { return difficulty_; }
    RobotAi ai() const override { return robot_ai_; }
    bool hold_fire() const override { return hold_fire_; }
    int next_sense_phase() override { return sense_phase_; }
    const std::vector<std::unique_ptr<Enemy>>& all() const override {
        return robots_;
    }
    const skynet::enemies::PlayerTrail& trail() const override {
        return trail_;
    }
    bool outdoor() const override { return outdoor_; }
    float player_eye() const override { return player_eye_; }

    void sound(int id, const retroeng::Vec3&,
               skynet::enemies::AisSoundSource) override {
        log.sounds.push_back(id);
    }
    void hit_sound(const retroeng::Vec3& at) override {
        log.hit_sounds.push_back(at);
    }
    void hurt_player(float points, DamageKind kind,
                     const retroeng::Vec3& at) override {
        log.hurts.push_back({points, kind, at});
    }
    void shoot(Enemy&, int ammo_type, const retroeng::Vec3& muzzle,
               const retroeng::Vec3& dir, float speed) override {
        log.shots.push_back({ammo_type, muzzle, dir, speed});
    }
    void raise_death_act(int act, int marker, Enemy&) override {
        log.acts.push_back({act, marker});
    }
    void destroyed(Enemy&, bool trap) override {
        ++log.destroyed;
        log.traps.push_back(trap);
    }

    AisData ais_;
    EnemyModels models_;
    CollisionWorld world_;
    retroeng::SimRandom rng_{1};
    Difficulty difficulty_ = Difficulty::medium;
    RobotAi robot_ai_ = RobotAi::Classic;
    bool hold_fire_ = false;
    int sense_phase_ = 1;
    std::vector<std::unique_ptr<Enemy>> robots_;
    skynet::enemies::PlayerTrail trail_;
    bool outdoor_ = false;
    float player_eye_ = 75.0f;
    EnemyEventLog log;
};

EnemyType walker_type() {
    EnemyType type = test_enemy_type(0, "walker", 7, 50);
    type.speed = 300;
    type.near = 100;
    type.turn = 1024;
    return type;
}

void enemy_type_and_bounds_test() {
    TestEnemyContext ctx(test_ais({walker_type()}));
    Enemy robot(ctx, 0, retroeng::Vec3{10.0f, 20.0f, 30.0f}, 0.5f, 0x1234);
    CHECK_EQ(std::string("walker"), robot.name());
    CHECK_EQ(7, robot.state());
    CHECK(near(50.0f, robot.hp()));
    CHECK(near(50.0f, robot.max_hp()));
    CHECK(near(300.0f, robot.move_speed()));
    // A type's turn is 11-bit units per second.
    CHECK(near(1024.0f / 2048.0f * 6.2831853f, robot.turn_rate(), 1e-4f));
    CHECK(!robot.is_stationary());
    CHECK(!robot.is_flying());
    CHECK(!robot.is_passive());
    CHECK(robot.alive());
    CHECK_EQ(0x1234, robot.marker_offset());
    CHECK(robot.position() == (retroeng::Vec3{10.0f, 20.0f, 30.0f}));
    CHECK(near(0.5f, robot.yaw()));
    // No models: the empty box is replaced by a 60-unit cube about the origin.
    CHECK(robot.bounds_centre() == retroeng::Vec3::zero());
    CHECK(near(60.0f, robot.body_height()));
    CHECK(near(60.0f, robot.body_size()));
    CHECK(near(45.0f, robot.radius()));
    CHECK(robot.centre() == robot.position());
    // Yaw 0 faces -Z; yaw 0.5 turns it round the Y axis.
    CHECK(near(-std::sin(0.5f), robot.forward().x));
    CHECK(near(-std::cos(0.5f), robot.forward().z));
    CHECK(near(0.0f, robot.forward().y));

    // A type without a name and a type out of the table.
    TestEnemyContext empty(test_ais({EnemyType{}}));
    Enemy unnamed(empty, 5, retroeng::Vec3{}, 0.0f);
    CHECK_EQ(std::string("type5"), unnamed.name());
    CHECK(near(60.0f, unnamed.hp()));
    CHECK(near(480.0f, unnamed.move_speed()));
}

void enemy_walk_speed_table_test() {
    CHECK(near(60.0f, Enemy::walk_speed_of("endoskel")));
    CHECK(near(59.0f, Enemy::walk_speed_of("T800PST")));
    CHECK(near(74.0f, Enemy::walk_speed_of("t-rexleg")));
    CHECK(near(0.0f, Enemy::walk_speed_of("globe")));

    EnemyType type = test_enemy_type(0, "T800PST", 7, 80);
    type.speed = 400;
    TestEnemyContext ctx(test_ais({type}));
    Enemy robot(ctx, 0, retroeng::Vec3{}, 0.0f);
    // A walker moves at its planted foot's measured speed, not the table speed.
    CHECK(near(59.0f, robot.move_speed()));
}

void enemy_dos_angle_test() {
    CHECK_EQ(0, Enemy::dos_angle(retroeng::Vec3{0.0f, 0.0f, -10.0f}));
    CHECK_EQ(1536, Enemy::dos_angle(retroeng::Vec3{10.0f, 0.0f, 0.0f}));
    CHECK_EQ(512, Enemy::dos_angle(retroeng::Vec3{-10.0f, 0.0f, 0.0f}));
    CHECK_EQ(1024, Enemy::dos_angle(retroeng::Vec3{0.0f, 0.0f, 10.0f}));
    CHECK_EQ(0, Enemy::dos_angle(retroeng::Vec3{0.5f, 0.0f, 0.5f}));
    // The DOS distance: the largest axis plus a quarter of the other two.
    CHECK(near(4.75f, Enemy::dos_distance(
                           retroeng::Vec3{3.0f, -4.0f, 0.0f})));
    CHECK(near(0.0f, Enemy::dos_distance(retroeng::Vec3{})));
    CHECK(near(10.0f,
               Enemy::dos_distance(retroeng::Vec3{-10.0f, 0.0f, 0.0f})));
}

void enemy_sense_test() {
    TestEnemyContext ctx(test_ais({walker_type()}));
    Enemy robot(ctx, 0, retroeng::Vec3{}, 0.0f);
    CHECK_EQ(1, robot.sense_count());
    const AisSenses senses =
        robot.sense(std::optional<retroeng::Vec3>{retroeng::Vec3{100.0f, 0.0f,
                                                                  -100.0f}});
    CHECK(senses.see);
    CHECK(near(160.0781f, senses.distance, 1e-3f));  // 3D, to his eye
    CHECK_EQ(1792, senses.angle);
    CHECK_EQ(1756, senses.bearing);  // his eye 75 up counts
    CHECK(!senses.blocked);
    // The counter runs down 1, 0, 3, 2, ...
    CHECK_EQ(0, robot.sense_count());
    robot.sense(std::optional<retroeng::Vec3>{retroeng::Vec3{100.0f, 0.0f,
                                                             -100.0f}});
    CHECK_EQ(3, robot.sense_count());
    CHECK(robot.perceived());
    CHECK(!robot.alerted());

    // A robot with nothing to see keeps the last answer.
    const EnemyType drone_type = test_enemy_type(0, "drone", 6, 40);
    TestEnemyContext other(test_ais({drone_type}));
    Enemy drone(other, 0, retroeng::Vec3{}, 0.0f);
    const AisSenses blind = drone.sense(std::nullopt);
    CHECK(!blind.see);
    CHECK(near(1e9f, blind.distance));

    // A hit sets the alert bit; the next look counts as seen with no range or
    // line-of-sight test.
    TestEnemyContext far_ctx(test_ais({walker_type()}));
    Enemy far(far_ctx, 0, retroeng::Vec3{}, 0.0f);
    far.take_damage(Damage{1.0f, DamageKind::Direct, retroeng::Vec3{}, false});
    CHECK(far.alerted());
    const AisSenses alerted = far.sense(
        std::optional<retroeng::Vec3>{retroeng::Vec3{0.0f, 0.0f, -5000.0f}});
    CHECK(alerted.see);
    CHECK(!far.alerted());
}

void enemy_line_of_sight_test() {
    TestEnemyContext ctx(test_ais({walker_type()}));
    Enemy robot(ctx, 0, retroeng::Vec3{}, 0.0f);
    CHECK(robot.line_of_sight(retroeng::Vec3{0.0f, 0.0f, -500.0f}));
    CHECK(robot.line_of_sight(retroeng::Vec3{0.0f, 0.0f, 500.0f}));
    // A wall between the eye and the soldier breaks the line.
    WallSource wall(-100.0f);
    ctx.world_.add(wall);
    CHECK(!robot.line_of_sight(retroeng::Vec3{0.0f, 0.0f, -500.0f}));
    CHECK(robot.line_of_sight(retroeng::Vec3{0.0f, 0.0f, 500.0f}));
}

void enemy_snap_to_ground_test() {
    TestEnemyContext ctx(test_ais({walker_type()}));
    FloorSource floor(0.0f);
    ctx.world_.add(floor);
    Enemy robot(ctx, 0, retroeng::Vec3{5.0f, 100.0f, 5.0f}, 0.0f);
    CHECK(robot.snap_to_ground(true));
    CHECK(near(0.0f, robot.position().y));
    CHECK(near(0.0f, robot.surface_at(retroeng::Vec3{120.0f, 400.0f, -80.0f})));
    // Where there is no floor the height stands.
    TestEnemyContext sky(test_ais({walker_type()}));
    Enemy in_air(sky, 0, retroeng::Vec3{0.0f, 7.0f, 0.0f}, 0.0f);
    CHECK(near(7.0f, in_air.surface_at(retroeng::Vec3{0.0f, 7.0f, 0.0f})));
}

void enemy_turret_aim_test() {
    EnemyType root = test_enemy_type(0, "grabbase", 7, 100);
    EnemyType turret = test_enemy_type(1, "smltrrt", 2, 100);
    turret.range = 800;
    turret.turn = 1024;
    turret.axis = 1;
    EnemySegment segment;
    segment.child_type = 1;
    root.segments.push_back(segment);

    TestEnemyContext ctx(test_ais({root, turret}));
    Enemy robot(ctx, 0, retroeng::Vec3{}, 0.0f);
    CHECK_EQ(static_cast<std::size_t>(1), robot.turrets().size());
    if (robot.turrets().empty()) {
        return;
    }
    EnemyPart* head = robot.turrets()[0];
    CHECK(near(0.0f, head->yaw));

    robot.tick(0.1f,
               std::optional<retroeng::Vec3>{retroeng::Vec3{300.0f, 0.0f, 0.0f}});
    CHECK(robot.sees());
    CHECK(near(-1024.0f / 2048.0f * 6.2831853f * 0.1f, head->yaw, 1e-3f));
    // A stationary robot holds its ground while the head tracks.
    CHECK(robot.position() == retroeng::Vec3::zero());
    robot.tick(0.1f,
               std::optional<retroeng::Vec3>{retroeng::Vec3{300.0f, 0.0f, 0.0f}});
    CHECK(near(-2.0f * 1024.0f / 2048.0f * 6.2831853f * 0.1f, head->yaw,
               1e-3f));
}

void enemy_fire_test() {
    EnemyType type = walker_type();
    type.near = 1000;  // parks: the soldier is "near"
    // DOS fire (0x137d10): a roll of rand & 0x3ff under rate x the fire
    // factor each DOS frame (rate 1024: every frame), a bolt at |speed| straight
    // at the eye (a walker's 18 under it), r*17/16 out from the muzzle; a
    // negative speed swaps the muzzle's X each shot.
    AisFire fire;
    fire.ammo = 3;
    fire.muzzle_x = 20;
    fire.speed = -100;
    fire.rate = 1024;
    fire.range = 1000;
    type.fire = fire;
    TestEnemyContext ctx(test_ais({type}));
    ctx.difficulty_.enemy_fire = 1.0f;
    Enemy robot(ctx, 0, retroeng::Vec3{}, 0.0f);
    // Seen from beyond dw6: inside it the sight test is skipped (0x13c62b).
    robot.sense(std::optional<retroeng::Vec3>{
        retroeng::Vec3{0.0f, 0.0f, -1500.0f}});

    const retroeng::Vec3 player{0.0f, 0.0f, -200.0f};
    robot.tick(0.05f, std::optional<retroeng::Vec3>{player});
    CHECK_EQ(1, robot.shots_fired());
    CHECK_EQ(static_cast<std::size_t>(1), ctx.log.shots.size());
    if (!ctx.log.shots.empty()) {
        const EnemyEventLog::Shot& shot = ctx.log.shots[0];
        CHECK_EQ(3, shot.ammo);
        const retroeng::Vec3 muzzle{-20.0f, 0.0f, 0.0f};
        const retroeng::Vec3 aim = player + retroeng::Vec3{0.0f, 57.0f, 0.0f};
        const retroeng::Vec3 dir = retroeng::normalize(aim - muzzle);
        CHECK(near(0.0f, retroeng::distance(dir, shot.dir), 1e-5f));
        CHECK(near(0.0f,
                   retroeng::distance(muzzle + dir * 42.0f, shot.muzzle),
                   1e-3f));
        CHECK(near(100.0f, shot.speed));
    }

    // The next frame's shot leaves the other muzzle.
    robot.tick(0.05f, std::optional<retroeng::Vec3>{player});
    CHECK_EQ(2, robot.shots_fired());
    if (ctx.log.shots.size() == 2) {
        CHECK(ctx.log.shots[0].muzzle.x < 0.0f);
        CHECK(ctx.log.shots[1].muzzle.x > 0.0f);
    }

    // Hold fire stops the trigger.
    TestEnemyContext held(test_ais({type}));
    held.hold_fire_ = true;
    Enemy quiet(held, 0, retroeng::Vec3{}, 0.0f);
    quiet.tick(0.05f, std::optional<retroeng::Vec3>{player});
    CHECK_EQ(0, quiet.shots_fired());
}

void enemy_damage_and_death_test() {
    EnemyType type = walker_type();
    TestEnemyContext ctx(test_ais({type}));
    Enemy robot(ctx, 0, retroeng::Vec3{}, 0.0f, 0x2000);
    robot.set_death_act(0x42);
    robot.set_death_state(4);

    robot.take_damage(Damage{20.0f, DamageKind::Direct, retroeng::Vec3{}, true});
    CHECK(near(30.0f, robot.hp()));
    CHECK(robot.alerted());
    CHECK_EQ(static_cast<std::size_t>(1), ctx.log.hit_sounds.size());
    if (!ctx.log.hit_sounds.empty()) {
        CHECK(ctx.log.hit_sounds[0] == (retroeng::Vec3{0.0f, 40.0f, 0.0f}));
    }

    robot.take_damage(Damage{40.0f, DamageKind::Direct, retroeng::Vec3{}, true});
    CHECK(robot.dead());
    CHECK(!robot.alive());
    CHECK_EQ(1, ctx.log.destroyed);
    CHECK_EQ(static_cast<std::size_t>(1), ctx.log.traps.size());
    CHECK(!ctx.log.traps[0]);  // not a trap
    CHECK_EQ(static_cast<std::size_t>(1), ctx.log.acts.size());
    if (!ctx.log.acts.empty()) {
        CHECK_EQ(0x42, ctx.log.acts[0].act);
        CHECK_EQ(0x2000, ctx.log.acts[0].marker);
    }
    CHECK_EQ(0xFF, robot.death_act());
    // A dead robot is no longer a target.
    robot.take_damage(Damage{100.0f, DamageKind::Direct, retroeng::Vec3{}, true});
    CHECK_EQ(1, ctx.log.destroyed);

    // No bit 2 in the state: no act on death.
    EnemyType quiet_type = walker_type();
    TestEnemyContext quiet_ctx(test_ais({quiet_type}));
    Enemy quiet(quiet_ctx, 0, retroeng::Vec3{}, 0.0f);
    quiet.set_death_act(0x42);
    quiet.set_death_state(1);
    quiet.take_damage(Damage{100.0f, DamageKind::Direct, retroeng::Vec3{}, true});
    CHECK(quiet.dead());
    CHECK(quiet_ctx.log.acts.empty());
}

/// A flying mine (motion kind 3: v1.01 0x13cf8d) within 200 of his eye sounds
/// 17 once and is alerted (#84).
void enemy_mine_arms_test() {
    constexpr int arm_sound = 17;
    EnemyType mine_type = test_enemy_type(0, "globe", 6, 50);
    mine_type.near = 25;
    mine_type.params.assign(36, 0);
    mine_type.params[27] = 3;
    mine_type.params[29] = 40;
    mine_type.params[30] = 200;
    mine_type.params[31] = arm_sound;
    TestEnemyContext ctx(test_ais({mine_type}));
    Enemy mine(ctx, 0, retroeng::Vec3{0.0f, 75.0f, 0.0f}, 0.0f);
    const auto tick = [&mine](float z) {
        mine.tick(0.01f, std::optional<retroeng::Vec3>{retroeng::Vec3{0.0f, 0.0f, z}});
    };
    tick(-201.0f);
    CHECK(ctx.log.sounds.empty());
    CHECK(!mine.snapshot().alert);
    tick(-199.0f);
    CHECK_EQ((std::vector<int>{arm_sound}), ctx.log.sounds);
    CHECK(mine.snapshot().alert);
    tick(-198.0f);
    CHECK_EQ(std::size_t{1}, ctx.log.sounds.size());
}

void enemy_trap_and_kamikaze_test() {
    EnemyType trap_type = test_enemy_type(0, "trap", 12, 20);
    TestEnemyContext ctx(test_ais({trap_type}));
    Enemy trap(ctx, 0, retroeng::Vec3{}, 0.0f);
    trap.make_dormant(50.0f);
    CHECK(near(50.0f, trap.dormant_distance()));
    // Dormant: unseen and untouchable; within reach it teleports in, alive
    // (state 12, 0x14305e), and never explodes.
    CHECK(!trap.alive());
    trap.take_damage(Damage{100.0f, DamageKind::Blast, retroeng::Vec3{}, false});
    CHECK(!trap.dead());
    CHECK(near(20.0f, trap.hp()));
    trap.tick(0.1f,
              std::optional<retroeng::Vec3>{retroeng::Vec3{0.0f, 0.0f, -60.0f}});
    CHECK(!trap.alive());
    trap.tick(0.1f,
              std::optional<retroeng::Vec3>{retroeng::Vec3{0.0f, -75.0f, -30.0f}});
    CHECK(trap.alive());  // his eye 30 off
    CHECK(!trap.dead());
    CHECK_EQ(0.0f, trap.dormant_distance());
    CHECK(ctx.log.traps.empty());

    // IMPROVED's flying mine: no fire parameters anywhere.
    EnemyType drone_type = test_enemy_type(0, "drone", 6, 40);
    drone_type.near = 200;
    TestEnemyContext drone_ctx(test_ais({drone_type}));
    drone_ctx.robot_ai_ = RobotAi::Improved;
    Enemy drone(drone_ctx, 0, retroeng::Vec3{}, 0.0f);
    CHECK(drone.is_flying());
    CHECK(drone.is_kamikaze());
    drone.tick(0.1f,
               std::optional<retroeng::Vec3>{retroeng::Vec3{0.0f, 0.0f, -120.0f}});
    CHECK(drone.dead());
    CHECK((!drone_ctx.log.traps.empty() && drone_ctx.log.traps[0]));

    // A machine with fire is not.
    EnemyType fighter_type = test_enemy_type(0, "drone", 6, 40);
    fighter_type.fire = AisFire{0, 0, 0, 1, 100, 64, 800, 0};
    TestEnemyContext fighter_ctx(test_ais({fighter_type}));
    Enemy fighter(fighter_ctx, 0, retroeng::Vec3{}, 0.0f);
    CHECK(!fighter.is_kamikaze());
}

void enemy_death_blast_test() {
    CHECK_EQ(75, Enemy::death_blast_damage(40.0f));
    CHECK_EQ(114, Enemy::death_blast_damage(0.0f));
    CHECK_EQ(44, Enemy::death_blast_damage(70.0f));
    CHECK_EQ(37, Enemy::death_blast_damage(77.0f));
    CHECK_EQ(0, Enemy::death_blast_damage(78.0f));
    CHECK_EQ(0, Enemy::death_blast_damage(115.0f));
    CHECK_EQ(0, Enemy::death_blast_damage(1000.0f));
}

void enemy_lifecycle_test() {
    TestEnemyContext ctx(test_ais({walker_type()}));
    Enemy robot(ctx, 0, retroeng::Vec3{}, 0.0f);

    robot.hide_until_spawned();
    CHECK(robot.hidden());
    CHECK(!robot.alive());
    robot.tick(0.1f, std::optional<retroeng::Vec3>{retroeng::Vec3{}});
    CHECK(!robot.dead());
    CHECK(robot.spawn_in());
    CHECK(!robot.hidden());
    CHECK(robot.alive());
    CHECK(!robot.spawn_in());

    CHECK(robot.retire());
    CHECK(robot.dead());
    CHECK_EQ(0xFF, robot.death_act());
    CHECK(!robot.retire());

    // Restoring a live snapshot revives the robot quietly; a dead snapshot
    // reports the change.
    TestEnemyContext other(test_ais({walker_type()}));
    Enemy saved(other, 0, retroeng::Vec3{1.0f, 2.0f, 3.0f}, 0.25f, 0x77);
    saved.set_spawn_source(0x88);
    saved.take_damage(
        Damage{10.0f, DamageKind::Direct, retroeng::Vec3{}, false});
    const RobotSnapshot shot = saved.snapshot();
    CHECK_EQ(0x77, shot.marker_offset);
    CHECK_EQ(0x88, shot.spawn_source);
    CHECK(near(40.0f, shot.hp));
    saved.take_damage(
        Damage{100.0f, DamageKind::Direct, retroeng::Vec3{}, false});
    CHECK(saved.dead());
    CHECK(!saved.restore(shot));  // a dead robot restored alive reports nothing
    CHECK(!saved.dead());
    CHECK(near(40.0f, saved.hp()));
    CHECK(saved.position() == (retroeng::Vec3{1.0f, 2.0f, 3.0f}));
    CHECK(near(0.25f, saved.yaw()));
    CHECK(saved.snapshot() == shot);

    // Loading a save where the robot had died reports the death.
    RobotSnapshot dead_shot = shot;
    dead_shot.dead = true;
    CHECK(saved.restore(dead_shot));
    CHECK(saved.dead());
    saved.restore(shot);
    CHECK(saved.snapshot() == shot);
}

void wreckage_throw_test() {
    EnemyType robot_type = test_enemy_type(0, "walker", 7, 50);
    EnemyDeathPart death;
    death.type = 88;
    death.x = 5;
    death.y = 10;
    death.z = 0;
    robot_type.death.push_back(death);

    TestEnemyContext ctx(test_ais({robot_type}));
    Enemy robot(ctx, 0, retroeng::Vec3{}, 0.0f);
    Wreckage wreckage;
    CHECK_EQ(1, wreckage.throw_parts(robot, ctx));
    CHECK_EQ(1, wreckage.count());
    CHECK_EQ(0, wreckage.exploded());
    const WreckPart& part = wreckage.parts()[0];
    CHECK(part.live);
    CHECK_EQ(88, part.type);
    CHECK(part.model == nullptr);
    CHECK(part.origin == part.position);
    CHECK(near(10.0f, retroeng::distance(part.position,
                                         retroeng::Vec3{5.0f, -10.0f, 0.0f})));
    // Thrown away from the root and lobbed up.
    CHECK(part.velocity.x > 0.0f);
    CHECK(part.velocity.y > 0.0f);
    const float speed = part.velocity.length();
    CHECK(speed >= 120.0f);
    CHECK(speed <= 120.0f + 127.0f);
    CHECK(part.angles == retroeng::Vec3::zero());
    CHECK(std::fabs(part.spin.x) >= 1024.0f / 2048.0f * 6.2831853f - 1e-4f);
    CHECK(std::fabs(part.spin.x) <= 2047.0f / 2048.0f * 6.2831853f + 1e-4f);

    // The pool holds 48 parts; a throw past it is dropped.
    for (int i = 0; i < Wreckage::capacity * 2; ++i) {
        wreckage.add(88, nullptr, retroeng::Vec3{1.0f, 0.0f, 0.0f},
                     retroeng::Vec3{}, ctx.rng_);
    }
    CHECK_EQ(Wreckage::capacity, wreckage.count());
    CHECK(!wreckage.add(88, nullptr, retroeng::Vec3{}, retroeng::Vec3{},
                        ctx.rng_));
    wreckage.clear();
    CHECK_EQ(0, wreckage.count());
    CHECK(!wreckage.parts()[0].live);
    CHECK_EQ(0, wreckage.exploded());
}

void wreckage_tick_test() {
    TestEnemyContext ctx(test_ais({test_enemy_type(0, "walker", 7, 50)}));
    Wreckage wreckage;
    CHECK(wreckage.add(88, nullptr, retroeng::Vec3{0.0f, 10.0f, 0.0f},
                       retroeng::Vec3{}, ctx.rng_));
    const WreckPart before = wreckage.parts()[0];
    wreckage.tick(0.5f, ctx.world_, nullptr);
    const WreckPart& falling = wreckage.parts()[0];
    CHECK(falling.live);
    CHECK(near(0.5f, falling.age));
    CHECK(near(before.velocity.y - Wreckage::gravity * 0.5f,
               falling.velocity.y));
    CHECK(near(before.position.y + falling.velocity.y * 0.5f, falling.position.y));
    // The spin turns the part.
    CHECK(falling.angles == before.spin * 0.5f);

    // The floor goes off under it.
    FloorSource floor(0.0f);
    ctx.world_.add(floor);
    Wreckage dropping;
    dropping.add(88, nullptr, retroeng::Vec3{0.0f, 30.0f, 0.0f},
                 retroeng::Vec3{}, ctx.rng_);
    int calls = 0;
    retroeng::Vec3 last;
    for (int i = 0; i < 200 && dropping.count() > 0; ++i) {
        dropping.tick(0.02f, ctx.world_,
                      [&](const retroeng::Vec3& at, const WreckPart&) {
                          ++calls;
                          last = at;
                      });
    }
    CHECK_EQ(1, calls);
    CHECK_EQ(0, dropping.count());
    CHECK_EQ(1, dropping.exploded());
    CHECK(near(0.0f, last.y, 1e-2f));

    // A part with nothing under it goes off by its lifetime or travel.
    Wreckage void_parts;
    void_parts.add(88, nullptr, retroeng::Vec3{0.0f, 0.0f, 0.0f},
                   retroeng::Vec3{}, ctx.rng_);
    for (int i = 0; i < 100 && void_parts.count() > 0; ++i) {
        void_parts.tick(0.1f, ctx.world_, nullptr);
    }
    CHECK_EQ(0, void_parts.count());
    CHECK_EQ(1, void_parts.exploded());
    void_parts.clear();
    CHECK_EQ(1, void_parts.exploded());  // Clear keeps the counter
}

// ---- DOS parity (CLASSIC) -------------------------------------------------

using OptVec3 = std::optional<retroeng::Vec3>;

// within dw6 of his eye a walker skips the sight test (0x13c62b) and
// keeps its last answer, round a corner too.
void enemy_close_sight_kept_test() {
    TestEnemyContext ctx(test_ais({walker_type()}));
    Enemy robot(ctx, 0, retroeng::Vec3{}, 0.0f);
    const OptVec3 feet{retroeng::Vec3{0.0f, 0.0f, -50.0f}};
    CHECK(robot.sense(OptVec3{retroeng::Vec3{0.0f, 0.0f, -500.0f}}).see);

    WallSource wall(-25.0f);
    ctx.world_.add(wall);
    for (int i = 0; i < 4; ++i) {
        CHECK(robot.sense(feet).see);
    }
}

// motion kind 3 (0x13cf8d) blows within dw29 of his eye, seen or not,
// armed or not, as a shot kill (ObjHit 0x139819, no trap).
EnemyType mine_type(int blow) {
    EnemyType type = test_enemy_type(0, "globe", 6, 50);
    type.params.assign(36, 0);
    type.params[27] = 3;
    type.params[29] = blow;
    type.params[30] = 200;
    type.params[31] = 17;
    type.fire = AisFire{0, 0, 0, 1, 100, 64, 800, 0};
    return type;
}

void enemy_mine_blows_test() {
    // 60 from his eye, 69 from his feet + 40: DOS waits for 40.
    TestEnemyContext far_ctx(test_ais({mine_type(40)}));
    Enemy far(far_ctx, 0, retroeng::Vec3{0.0f, 75.0f, -60.0f}, 0.0f);
    far.tick(0.001f, OptVec3{retroeng::Vec3{}});
    CHECK(!far.dead());

    // Behind a wall, armed: 30 from his eye blows it all the same.
    TestEnemyContext ctx(test_ais({mine_type(40)}));
    WallSource wall(-15.0f);
    ctx.world_.add(wall);
    Enemy mine(ctx, 0, retroeng::Vec3{0.0f, 75.0f, -30.0f}, 0.0f);
    mine.tick(0.001f, OptVec3{retroeng::Vec3{}});
    CHECK(mine.dead());
    CHECK((!ctx.log.traps.empty() && !ctx.log.traps[0]));
}

// the script's Distance is 3D to his eye (0x12abe9 -> 0x13bf00).
void enemy_sense_eye_test() {
    TestEnemyContext ctx(test_ais({walker_type()}));
    Enemy robot(ctx, 0, retroeng::Vec3{}, 0.0f);
    const AisSenses senses =
        robot.sense(OptVec3{retroeng::Vec3{100.0f, 0.0f, -100.0f}});
    CHECK(near(160.0781f, senses.distance, 1e-3f));
}

// Bearing is the angle between the 3D way to his eye and the
// facing (0x12abfd); his height counts.
void enemy_sense_bearing_test() {
    TestEnemyContext ctx(test_ais({walker_type()}));
    Enemy robot(ctx, 0, retroeng::Vec3{}, 0.0f);
    const AisSenses right =
        robot.sense(OptVec3{retroeng::Vec3{100.0f, 0.0f, -100.0f}});
    CHECK_EQ(1756, right.bearing);
    CHECK_EQ(1792, right.angle);

    const AisSenses above =
        robot.sense(OptVec3{retroeng::Vec3{0.0f, 425.0f, -10.0f}});
    CHECK_EQ(505, above.bearing);
}

// the bomber's range is the exact distance (0x13cfe8 -> 0x14d775).
EnemyType bomber_type(int range) {
    EnemyType type = test_enemy_type(0, "bomber", 9, 100);
    type.params.assign(36, 0);
    type.params[26] = 4;
    type.params[27] = range;
    type.params[28] = 1024;
    type.params[30] = 10;
    type.params[32] = 19;
    return type;
}

void enemy_bomb_range_test() {
    // 100 away exactly, 95 by the approximate distance.
    TestEnemyContext ctx(test_ais({bomber_type(97)}));
    ctx.difficulty_ = Difficulty::high;
    Enemy bomber(ctx, 0, retroeng::Vec3{}, 0.0f);
    bomber.tick(0.01f, OptVec3{retroeng::Vec3{80.0f, -75.0f, 60.0f}});
    CHECK_EQ(0, bomber.shots_fired());

    TestEnemyContext near_ctx(test_ais({bomber_type(101)}));
    near_ctx.difficulty_ = Difficulty::high;
    Enemy close(near_ctx, 0, retroeng::Vec3{}, 0.0f);
    close.tick(0.01f, OptVec3{retroeng::Vec3{80.0f, -75.0f, 60.0f}});
    CHECK_EQ(1, close.shots_fired());
}

// An HK whose script sets var 56 to 2000 and waits, climbing at once.
EnemyType hk_type() {
    EnemyType type = test_enemy_type(0, "hk", 9, 100);
    type.params.assign(36, 0);
    type.params[4] = 100;
    type.params[7] = 10000;
    type.params[8] = 100000;
    type.script_va = k_base;
    return type;
}

AisData hk_ais() {
    return AisData(AisData::v101(), {hk_type()}, std::vector<AmmoType>{},
                   {script_op(0, AisOpKind::Set, 56, 2000),
                    script_op(1, AisOpKind::Wait, 7000),
                    script_op(2, AisOpKind::Goto, 0, 0, 0,
                              AisPredicate::Unknown, AisCompare::None, 1)},
                   std::vector<AisAnimBlock>{});
}

// climbing, 0x13cb00 clamps var 56 itself to 400; it holds till
// the next SET 56.
void enemy_hk_speed_cap_test() {
    TestEnemyContext ctx(hk_ais());
    ctx.outdoor_ = true;
    Enemy hk(ctx, 0, retroeng::Vec3{}, 0.0f);
    REQUIRE(hk.brain() != nullptr);
    CHECK_EQ(2000, hk.brain()->var(56, 0));
    hk.tick(0.1f, OptVec3{retroeng::Vec3{0.0f, 0.0f, -2000.0f}});
    CHECK_EQ(400, hk.brain()->var(56, 0));
}

// indoors the floor climb never runs ([0x54c96] == 1 only): the HK
// sinks toward his eye.
void enemy_hk_indoor_test() {
    TestEnemyContext ctx(hk_ais());
    Enemy hk(ctx, 0, retroeng::Vec3{0.0f, 500.0f, 0.0f}, 0.0f);
    hk.tick(0.1f, OptVec3{retroeng::Vec3{0.0f, 0.0f, -2000.0f}});
    CHECK(hk.position().y < 500.0f);
}

// a walker looks from 0xF over its origin at his eye (0x13c4da,
// 0x13c64e): a ledge between the two blocks it.
void enemy_walker_sight_line_test() {
    TestEnemyContext ctx(test_ais({walker_type()}));
    FloorSource ledge(40.0f);
    ctx.world_.add(ledge);
    Enemy robot(ctx, 0, retroeng::Vec3{}, 0.0f);
    CHECK(!robot.line_of_sight(retroeng::Vec3{0.0f, 0.0f, -500.0f}));
}

// a dormant robot wakes by the 3D distance to his eye (0x14305e).
void enemy_dormant_eye_test() {
    EnemyType trap_type = test_enemy_type(0, "trap", 12, 20);
    TestEnemyContext ctx(test_ais({trap_type}));
    Enemy trap(ctx, 0, retroeng::Vec3{}, 0.0f);
    trap.make_dormant(50.0f);
    trap.tick(0.1f, OptVec3{retroeng::Vec3{0.0f, -75.0f, -40.0f}});
    CHECK(trap.alive());
}

// a walker takes the next trail point within 25 by the 3D distance
// (0x13c6a8): a point 100 over it is not reached.
void enemy_walker_reach_test() {
    EnemyType type = walker_type();
    type.near = 0;
    TestEnemyContext walker_ctx(test_ais({type}));
    Enemy robot(walker_ctx, 0, retroeng::Vec3{}, 0.0f);
    const OptVec3 feet{retroeng::Vec3{0.0f, 0.0f, -1000.0f}};
    walker_ctx.trail_.record(retroeng::Vec3{0.0f, 100.0f, 50.0f}, 1);
    walker_ctx.trail_.record(retroeng::Vec3{0.0f, 100.0f, -10.0f}, 1);
    robot.tick(0.01f, feet);
    const int held = robot.snapshot().node;
    CHECK(held != 0);
    walker_ctx.trail_.record(retroeng::Vec3{0.0f, 100.0f, -20.0f}, 2);
    robot.tick(0.01f, feet);
    CHECK_EQ(held, robot.snapshot().node);
}

// armour regen is 16.16 in the table (0x5c510): 0x666, 0x3d7, 0x333.
void difficulty_regen_test() {
    CHECK_EQ(0x0666 / 65536.0f, Difficulty::low.armour_regen);
    CHECK_EQ(0x03d7 / 65536.0f, Difficulty::medium.armour_regen);
    CHECK_EQ(0x0333 / 65536.0f, Difficulty::high.armour_regen);
}

// CLASSIC runs the script once a DOS frame (0x12aa00); an expired WAIT
// resumes on the frame after (the frame that ran it out only counts down).
void ais_dos_frame_clock_test() {
    auto ops = script({
        script_op(0, AisOpKind::Sound, 1),
        script_op(1, AisOpKind::Wait, 1),
        script_op(2, AisOpKind::Goto, 0, 0, 0, AisPredicate::Unknown,
                  AisCompare::None, 0),
    });
    auto anims = test_anims();
    AisBrain brain(ops, anims, k_base);
    int sounds = 0;
    for (int i = 0; i < 70; ++i) {
        brain.update(1.0f / 35.0f, k_unseen, skynet::enemies::AnimStep::Run,
                     skynet::enemies::ScriptClock::DosFrame);
        sounds += static_cast<int>(brain.sounds().size());
    }
    CHECK_EQ(35, sounds);

    // No DOS frame this tick: nothing runs.
    brain.update(1.0f / 35.0f, k_unseen, skynet::enemies::AnimStep::Run,
                 skynet::enemies::ScriptClock::NoFrame);
    brain.update(1.0f / 35.0f, k_unseen, skynet::enemies::AnimStep::Run,
                 skynet::enemies::ScriptClock::NoFrame);
    CHECK(brain.sounds().empty());

    // A walker's VM runs only on frames whose stepper bits hold 1 (0x13c614):
    // here the walk's flagged last entry, 0.1 s of each 0.4 s cycle.
    auto counting = script({
        script_op(0, AisOpKind::Anim, 0, 0, 0, AisPredicate::Unknown,
                  AisCompare::None, -1, k_walk),
        script_op(1, AisOpKind::Add, 40, 1),
        script_op(2, AisOpKind::Goto, 0, 0, 0, AisPredicate::Unknown,
                  AisCompare::None, 1),
    });
    AisBrain walker(counting, anims, k_base);
    for (int i = 0; i < 35; ++i) {
        walker.update(1.0f / 35.0f, k_unseen, skynet::enemies::AnimStep::Run,
                      skynet::enemies::ScriptClock::DosFrame);
    }
    CHECK(walker.var(40, 0) > 3);
    CHECK(walker.var(40, 0) < 15);
}

// A CLASSIC walker aims at his eye as it stands, crouched too: 0xd49b8
// less [0x8de9] / 2 (0x13c8a6), 35 - 8 over his feet.
void enemy_crouch_aim_test() {
    EnemyType type = walker_type();
    AisFire fire;
    fire.ammo = 3;
    fire.speed = 100;
    fire.rate = 1024;
    fire.range = 1000;
    type.fire = fire;
    TestEnemyContext ctx(test_ais({type}));
    ctx.difficulty_.enemy_fire = 1.0f;
    ctx.player_eye_ = 35.0f;
    Enemy robot(ctx, 0, retroeng::Vec3{}, 0.0f);
    const retroeng::Vec3 player{0.0f, 0.0f, -300.0f};
    robot.tick(0.05f, OptVec3{player});
    REQUIRE_EQ(std::size_t{1}, ctx.log.shots.size());
    const retroeng::Vec3 aim = player + retroeng::Vec3{0.0f, 27.0f, 0.0f};
    CHECK(near(0.0f, retroeng::distance(retroeng::normalize(aim),
                                        ctx.log.shots[0].dir),
               1e-5f));
}

}  // namespace

TEST_SUITE("enemies") {

TEST_CASE("enemies: difficulty defaults test") {
    difficulty_defaults_test();
}

TEST_CASE("enemies: difficulty level test") {
    difficulty_level_test();
}

TEST_CASE("enemies: difficulty mods test") {
    difficulty_mods_test();
}

TEST_CASE("enemies: tick window cell test") {
    tick_window_cell_test();
}

TEST_CASE("enemies: tick window contains test") {
    tick_window_contains_test();
}

TEST_CASE("enemies: robot anims roles test") {
    robot_anims_roles_test();
}

TEST_CASE("enemies: robot anims branches test") {
    robot_anims_branches_test();
}

TEST_CASE("enemies: robot anims missing test") {
    robot_anims_missing_test();
}

TEST_CASE("enemies: robot anims role of test") {
    robot_anims_role_of_test();
}

TEST_CASE("enemies: ais if goto sound anim test") {
    ais_if_goto_sound_anim_test();
}

TEST_CASE("enemies: ais wait and freeze test") {
    ais_wait_and_freeze_test();
}

TEST_CASE("enemies: ais set add setfn test") {
    ais_set_add_setfn_test();
}

TEST_CASE("enemies: ais if compare test") {
    ais_if_compare_test();
}

TEST_CASE("enemies: ais predicates test") {
    ais_predicates_test();
}

TEST_CASE("enemies: ais animation frames test") {
    ais_animation_frames_test();
}

TEST_CASE("enemies: ais loop not restarted test") {
    ais_loop_not_restarted_test();
}

TEST_CASE("enemies: ais script rate test") {
    ais_script_rate_test();
}

TEST_CASE("enemies: enemy models describe test") {
    enemy_models_describe_test();
}

TEST_CASE("enemies: enemy models lookup test") {
    enemy_models_lookup_test();
}

TEST_CASE("enemies: enemy part local and forward test") {
    enemy_part_local_and_forward_test();
}

TEST_CASE("enemies: enemy part walk test") {
    enemy_part_walk_test();
}

TEST_CASE("enemies: path vehicle pickup test") {
    path_vehicle_pickup_test();
}

TEST_CASE("enemies: path vehicle drive end test") {
    path_vehicle_drive_end_test();
}

TEST_CASE("enemies: path vehicle stop test") {
    path_vehicle_stop_test();
}

TEST_CASE("enemies: path vehicle loop test") {
    path_vehicle_loop_test();
}

TEST_CASE("enemies: path vehicle drive seconds test") {
    path_vehicle_drive_seconds_test();
}

TEST_CASE("enemies: path vehicle window test") {
    path_vehicle_window_test();
}

TEST_CASE("enemies: path vehicle stand at test") {
    path_vehicle_stand_at_test();
}

TEST_CASE("enemies: path vehicle snapshot test") {
    path_vehicle_snapshot_test();
}

TEST_CASE("enemies: path vehicles manager test") {
    path_vehicles_manager_test();
}

TEST_CASE("enemies: enemy type and bounds test") {
    enemy_type_and_bounds_test();
}

TEST_CASE("enemies: enemy walk speed table test") {
    enemy_walk_speed_table_test();
}

TEST_CASE("enemies: enemy dos angle test") {
    enemy_dos_angle_test();
}

TEST_CASE("enemies: enemy sense test") {
    enemy_sense_test();
}

TEST_CASE("enemies: enemy line of sight test") {
    enemy_line_of_sight_test();
}

TEST_CASE("enemies: enemy snap to ground test") {
    enemy_snap_to_ground_test();
}

TEST_CASE("enemies: enemy turret aim test") {
    enemy_turret_aim_test();
}

TEST_CASE("enemies: enemy fire test") {
    enemy_fire_test();
}

TEST_CASE("enemies: enemy damage and death test") {
    enemy_damage_and_death_test();
}

TEST_CASE("enemies: enemy trap and kamikaze test") {
    enemy_trap_and_kamikaze_test();
}

TEST_CASE("enemies: enemy mine arms test") {
    enemy_mine_arms_test();
}

TEST_CASE("enemies: enemy death blast test") {
    enemy_death_blast_test();
}

TEST_CASE("enemies: enemy lifecycle test") {
    enemy_lifecycle_test();
}

TEST_CASE("enemies: wreckage throw test") {
    wreckage_throw_test();
}

TEST_CASE("enemies: wreckage tick test") {
    wreckage_tick_test();
}

TEST_CASE("enemies: dos close sight kept") {
    enemy_close_sight_kept_test();
}

TEST_CASE("enemies: dos mine blows") {
    enemy_mine_blows_test();
}

TEST_CASE("enemies: dos sense eye") {
    enemy_sense_eye_test();
}

TEST_CASE("enemies: dos sense bearing") {
    enemy_sense_bearing_test();
}

TEST_CASE("enemies: dos bomb range") {
    enemy_bomb_range_test();
}

TEST_CASE("enemies: dos hk speed cap") {
    enemy_hk_speed_cap_test();
}

TEST_CASE("enemies: dos hk indoor") {
    enemy_hk_indoor_test();
}

TEST_CASE("enemies: dos walker sight line") {
    enemy_walker_sight_line_test();
}

TEST_CASE("enemies: dos dormant eye") {
    enemy_dormant_eye_test();
}

TEST_CASE("enemies: dos walker reach") {
    enemy_walker_reach_test();
}

TEST_CASE("enemies: dos difficulty regen") {
    difficulty_regen_test();
}

TEST_CASE("enemies: dos frame clock") {
    ais_dos_frame_clock_test();
}

TEST_CASE("enemies: dos crouch aim") {
    enemy_crouch_aim_test();
}

}  // TEST_SUITE

}  // namespace skynet_tests
