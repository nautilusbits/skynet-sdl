#include "support/test_support.h"

#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <map>
#include <memory>
#include <random>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "support/bytes_builder.h"
#include "retroeng/core/file_io.h"
#include "formats/briefing.h"
#include "formats/game_data.h"
#include "formats/map_file.h"
#include "formats/transfrm_prs.h"
#include "world/behaviour/act_rules.h"
#include "world/behaviour/behaviour_events.h"
#include "world/behaviour/behaviour_model.h"
#include "world/behaviour/behaviour_snapshot.h"
#include "world/behaviour/dynamic_colliders.h"
#include "world/behaviour/level_behaviour.h"
#include "world/behaviour/mission_progress.h"

namespace skynet_tests {

using skynet::formats::Briefing;
using skynet::formats::ByteSpan;
using skynet::formats::GameData;
using retroeng::Mat4;
using retroeng::Vec3;
using retroeng::physics::Box;
using retroeng::physics::Triangle;
using skynet::formats::MapEntity;
using skynet::formats::MapFile;
using skynet::formats::TransfrmPrs;
using skynet::behaviour::ActKind;
using skynet::behaviour::ActRules;
using skynet::behaviour::BehaviourModel;
using skynet::behaviour::BehaviourSnapshot;
using skynet::behaviour::DestroyEvent;
using skynet::behaviour::DoorwaySnapshot;
using skynet::behaviour::DynamicColliders;
using skynet::behaviour::HitPointSnapshot;
using skynet::behaviour::LightSnapshot;
using skynet::behaviour::MoverSnapshot;
using skynet::behaviour::RecordBytes;
using skynet::behaviour::TriggerSnapshot;
using skynet::behaviour::WreckSnapshot;
using skynet::behaviour::PathVehicleSnapshot;
using skynet::behaviour::EffectLog;
using skynet::behaviour::EntityPose;
using skynet::behaviour::EntityPoses;
using skynet::behaviour::ExitRequest;
using skynet::behaviour::LevelBehaviour;
using skynet::behaviour::MoverTravel;
using skynet::behaviour::PlayerProbe;
using skynet::behaviour::BehaviourListener;
using skynet::behaviour::MissionProgress;
using skynet::behaviour::NodeKind;
using skynet::behaviour::MoverFamily;
using skynet::behaviour::OnFire;
using skynet::behaviour::ProgressSnapshot;

namespace {

ByteSpan span(const std::string& text) {
    return ByteSpan{reinterpret_cast<const std::uint8_t*>(text.data()),
                    text.size()};
}

bool near(float expected, float actual, float tolerance = 1e-4f) {
    return std::fabs(expected - actual) <= tolerance;
}

/// A one-cell map with a single variant-1 mesh named `name`, at (100, -200,
/// 300) with pitch 0x7FF, yaw 0x900 and roll 0x1234.
Bytes build_named_mesh_map(const std::string& name) {
    const auto body =
        static_cast<std::uint32_t>(MapFile::grid_offset + 4);
    Bytes bytes;
    bytes.u32(0).u32(1).u32(1).u32(MapFile::grid_offset).u32(0xFFFFFFFF);
    bytes.ascii(name);
    bytes.zeros(static_cast<std::size_t>(MapFile::name_length - name.size()));
    bytes.pad_to(MapFile::defaults_head_offset).u32(0).zeros(4).u32(2);
    bytes.pad_to(MapFile::grid_offset).u32(body);
    bytes.u32(0)
        .u32(0)
        .u32(100)
        .u32(static_cast<std::uint32_t>(-200))
        .u32(300)
        .u8(1)
        .u32(body + MapFile::head_length)
        .u32(0x7FF)
        .u32(0x900)
        .u32(0x1234)
        .u16(0)
        .u16(0)
        .u16(0)
        .u8(0)
        .u32(0);
    return bytes;
}

const char* k_sample =
    "[EN]\r\n[009]\r\nDestroy the base.\r\nGet out.\r\n####\r\n%%%%\r\n"
    "[BR]\r\n[v00012]\r\n[001]\r\nHello there.\r\n####\r\nSecond line\r\n"
    "wrapped.\r\n####\r\n[002]\r\nReply.\r\n####\r\n[000.102.3]\r\n"
    "ignored\r\n####\r\n%%%%\r\n"
    "[M1]\r\n####\r\n####\r\nCamp defenses destroyed\r\n####\r\n%%%%\r\n"
    "[M3]\r\nThird\r\n####\r\nTrailing\r\n%%%%\r\n"
    "[G2]\r\n####\r\nHint two\r\n####\r\n%%%%\r\n"
    "[TA]\r\ntachkftr tacscout\r\n####\r\ntacdrone\r\n%%%%\r\n";

/// A throw-away folder under the system temp directory, removed when the test
/// ends.
class TempDir {
public:
    TempDir() {
        static std::atomic<int> counter{0};
        const std::string base =
            std::filesystem::temp_directory_path().u8string();
        char suffix[128];
        std::snprintf(suffix, sizeof(suffix), "skynet-behaviour-tests-%d-%d",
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

void write_bytes(const std::string& path,
                 const std::vector<std::uint8_t>& bytes) {
    retroeng::FileWriter writer(path);
    if (!bytes.empty()) {
        writer.write(bytes.data(), bytes.size());
    }
    writer.close();
}

/// A BSA archive of unencrypted entries (u16 count, data, 18-byte TOC).
std::vector<std::uint8_t> make_archive(
    const std::vector<std::pair<std::string, std::string>>& entries) {
    Bytes bytes;
    bytes.u16(static_cast<int>(entries.size()));
    for (const auto& entry : entries) {
        bytes.raw(reinterpret_cast<const std::uint8_t*>(entry.second.data()),
                  entry.second.size());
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

/// A data folder as GameData::open sees SkyNET, with `briefing` in
/// MDMDBRIF.BSA (null when the archive should be absent).
std::unique_ptr<GameData> make_data(
    const TempDir& root,
    const std::vector<std::pair<std::string, std::string>>* briefing) {
    retroeng::create_directories(root.path());
    write_bytes(retroeng::path_join(root.path(), "MDMDMAP2.BSA"), {});
    if (briefing) {
        write_bytes(retroeng::path_join(root.path(), "MDMDBRIF.BSA"),
                    make_archive(*briefing));
    }
    return GameData::open(root.path());
}

void counter_takes_sections_in_order_test() {
    const Briefing briefing = Briefing::parse(span(k_sample));
    MissionProgress progress = MissionProgress::from(briefing);

    CHECK_EQ(5, progress.total());
    CHECK_EQ(5, progress.left());
    CHECK(!progress.complete());
    CHECK(!progress.failed());

    // [M1]'s blank entries count too; the line shows at the last one.
    CHECK_EQ(std::string(""), progress.take(0));
    CHECK_EQ(std::string(""), progress.take(0));
    CHECK_EQ(std::string("Camp defenses destroyed"), progress.take(0));
    CHECK_EQ(std::string(""), progress.take(0));
    CHECK_EQ(std::string("Third"), progress.take(2));

    CHECK_EQ(0, progress.left());
    CHECK(progress.complete());

    // Once the counter is spent the act does nothing at all.
    CHECK_EQ(std::string(""), progress.take(0));
    CHECK_EQ(0, progress.left());
}

void hints_and_failure_test() {
    const Briefing briefing = Briefing::parse(span(k_sample));
    MissionProgress progress(5, briefing);

    CHECK_EQ(std::string("Hint two"), progress.hint_text(1));
    CHECK_EQ(std::string(""), progress.hint_text(0));
    CHECK_EQ(std::string(""), progress.hint_text(-1));
    CHECK_EQ(std::string(""),
             progress.hint_text(Briefing::hint_sections));

    progress.fail();
    CHECK(progress.failed());
}

void snapshot_restore_and_reset_test() {
    const Briefing briefing = Briefing::parse(span(k_sample));
    MissionProgress progress(5, briefing);
    CHECK_EQ(std::string(""), progress.take(0));
    CHECK_EQ(std::string(""), progress.take(1));
    progress.fail();

    const ProgressSnapshot saved = progress.snapshot();
    CHECK_EQ(3, saved.left);
    CHECK(!saved.complete);
    CHECK(saved.failed);
    CHECK_EQ((std::vector<int>{1, 1, 0, 0, 0}), saved.cursor);

    MissionProgress restored(5, briefing);
    restored.restore(saved);
    CHECK_EQ(3, restored.left());
    CHECK(restored.failed());
    // Section 0's cursor stands at 1: the next entry is the second blank one.
    CHECK_EQ(std::string(""), restored.take(0));
    CHECK_EQ(std::string("Camp defenses destroyed"), restored.take(0));

    restored.reset();
    CHECK_EQ(5, restored.left());
    CHECK(!restored.complete());
    CHECK(!restored.failed());
    CHECK_EQ(std::string(""), restored.take(0));

    // A shorter saved cursor is padded with zeros.
    MissionProgress padded(5, briefing);
    padded.restore(ProgressSnapshot{2, true, false, {1}});
    CHECK_EQ(2, padded.left());
    CHECK(padded.complete());
    CHECK_EQ(std::string(""), padded.take(0));
    CHECK_EQ(std::string("Third"), padded.take(2));
}

void zero_objectives_never_complete_test() {
    MissionProgress progress(0);
    CHECK_EQ(std::string(""), progress.take(0));
    CHECK_EQ(0, progress.left());
    CHECK(!progress.complete());
}

void load_briefing_from_archive_test() {
    const TempDir root;
    const std::vector<std::pair<std::string, std::string>> briefing = {
        {"001.TXT", k_sample}};
    const std::unique_ptr<GameData> data = make_data(root, &briefing);
    CHECK(data != nullptr);
    if (!data) {
        return;
    }

    MissionProgress progress = MissionProgress::load(*data, 1);
    CHECK_EQ(5, progress.total());
    CHECK_EQ(5, progress.left());
    // The first [M1] entry is blank; the line comes on the third.
    CHECK_EQ(std::string(""), progress.take(0));
    CHECK_EQ(std::string(""), progress.take(0));
    CHECK_EQ(std::string("Camp defenses destroyed"), progress.take(0));
    CHECK_EQ(std::string("Hint two"), progress.hint_text(1));
}

void load_without_briefing_test() {
    const TempDir root;
    const std::unique_ptr<GameData> data = make_data(root, nullptr);
    CHECK(data != nullptr);
    if (!data) {
        return;
    }
    CHECK_EQ(0, MissionProgress::load(*data, 1).total());
}

void load_missing_map_text_test() {
    const TempDir root;
    const std::vector<std::pair<std::string, std::string>> briefing = {
        {"002.TXT", k_sample}};
    const std::unique_ptr<GameData> data = make_data(root, &briefing);
    CHECK(data != nullptr);
    if (!data) {
        return;
    }
    CHECK_EQ(0, MissionProgress::load(*data, 1).total());
    // The next map's text is there.
    CHECK_EQ(5, MissionProgress::load(*data, 2).total());
}

void act_rules_mover_params_test() {
    struct Case {
        int act;
        MoverFamily family;
        int axis;
        float span;
        float sign;
        float speed;
    };
    // BIGDOOR leaf; its twin; long travel runs fast; MAP.233's lift; the 5F
    // slider; a swing; the wall monitor's instant half turn; a continuous
    // rotator; a signed p6 (65024 = -512, two flips); a zero slide.
    const Case cases[] = {
        {0x41, MoverFamily::Slide, 0, 128.0f, 1.0f, 70.0f},
        {0x42, MoverFamily::Slide, 0, 128.0f, -1.0f, 70.0f},
        {0x63, MoverFamily::Slide, 1, 2048.0f, 1.0f, 140.0f},
        {0xa5, MoverFamily::Slide, 1, 688.0f, 1.0f, 70.0f},
        // Free fall: 128 u at g 392.
        {0x5f, MoverFamily::Slide5F, 2, 128.0f, 1.0f, 158.39f},
        {0xa9, MoverFamily::Swing, 1, 512.0f, 1.0f, 512.0f},
        {0x37, MoverFamily::Rot, 1, 1024.0f, 1.0f, 0.0f},
        // 0x200 a second, a quarter turn (v1.01 0x138544).
        {0x3b, MoverFamily::Rot, 1, 2048.0f, 1.0f, 512.0f},
        {0x31, MoverFamily::Jump, 0, 512.0f, -1.0f, 0.0f},
        // +p6 whatever the parity (0x13832f).
        {0x34, MoverFamily::Jump, 2, 512.0f, 1.0f, 0.0f},
        {0xbd, MoverFamily::Slide, 0, 0.0f, 1.0f, 70.0f},
    };
    for (const Case& c : cases) {
        const auto p = ActRules::mover(c.act);
        CHECK(p.has_value());
        if (!p) {
            continue;
        }
        CHECK(p->family == c.family);
        CHECK_EQ(c.axis, p->axis);
        CHECK(std::fabs(p->span - c.span) < 1e-3f);
        CHECK(std::fabs(p->sign - c.sign) < 1e-6f);
        CHECK(std::fabs(p->speed - c.speed) < 0.01f);
    }

    // Only a continuous rotator spins.
    CHECK(ActRules::mover(0x3b)->spins());
    CHECK(!ActRules::mover(0x37)->spins());
    CHECK(!ActRules::mover(0x60).has_value());
}

void act_rules_kinds_test() {
    CHECK(ActRules::rule(0x1C).kind == ActKind::Hint);
    CHECK(ActRules::rule(0x26).on_fire == OnFire::Retire);
    CHECK(ActRules::rule(0x2B).kind == ActKind::Fail);
    CHECK_EQ(40, ActRules::rule(0xDB).p4);
    CHECK(ActRules::rule(ActRules::prox_gate).on_fire == OnFire::Force1);
    CHECK(ActRules::rule(0x01, 2).kind == ActKind::Light);
    // A light act on a mesh is not a light.
    CHECK(ActRules::rule(0x01, 1).kind == ActKind::Inert);
    CHECK(ActRules::rule(0x60).kind == ActKind::Undecoded);
    CHECK(ActRules::rule(0xd9).on_fire == OnFire::Swap);
    CHECK(ActRules::rule(0xd9).p4 == -112);
    CHECK(ActRules::rule(0x0D).p6 == 0x0D);
    CHECK(ActRules::is_mover(0x41));
    CHECK(!ActRules::is_mover(0x60));
    CHECK(ActRules::is_destructible(ActRules::destruct_ramp));
    CHECK(ActRules::is_prox_chain(ActRules::prox_chain_b));
    CHECK(ActRules::is_trigger(ActRules::exit_act) == false);
    CHECK(ActRules::is_trigger(ActRules::prox_gate));
    CHECK_EQ(std::string("toggle"), std::string(ActRules::light_op(0x01)));
    CHECK_EQ(std::string("fade_up"), std::string(ActRules::light_op(0x0D)));
    CHECK_EQ(std::string("fade_down"),
             std::string(ActRules::light_op(0x12)));
    CHECK_EQ(17u, ActRules::sound_one_shot().size());
    CHECK_EQ(5u, ActRules::water_acts().size());
    CHECK_EQ(0xda, ActRules::water_acts().at(0xd9).partner);
    CHECK_EQ(112, ActRules::water_acts().at(0xda).delta);
}

void behaviour_model_placement_test() {
    const auto parsed =
        MapFile::parse(ByteSpan{build_named_mesh_map("WRECK")});
    CHECK(parsed.has_value());
    if (!parsed || parsed->entities().empty()) {
        return;
    }
    const MapEntity& e = parsed->entities().at(0);

    const Vec3 pos = BehaviourModel::position(e);
    CHECK(near(100.0f, pos.x));
    CHECK(near(200.0f, pos.y));   // DOS y down -> level y up
    CHECK(near(-300.0f, pos.z));  // DOS z -> level -z

    const Vec3 euler = BehaviourModel::euler(e);
    CHECK(near(0x7FF, euler.x));
    CHECK(near(0x100, euler.y));  // 0x900 & 0x7FF
    CHECK(near(0x234, euler.z));  // 0x1234 & 0x7FF

    const Mat4 placed =
        BehaviourModel::placement(Vec3{0.0f, 0.0f, 0.0f}, Vec3{5.0f, -6.0f, 7.0f});
    const Vec3 origin = placed.transform_point(Vec3{0.0f, 0.0f, 0.0f});
    CHECK(near(5.0f, origin.x));
    CHECK(near(-6.0f, origin.y));
    CHECK(near(7.0f, origin.z));

    // A quarter turn about Y (512 of 2048) takes -Z to -X.
    const Mat4 yaw = BehaviourModel::placement(Vec3{0.0f, 512.0f, 0.0f},
                                               Vec3{0.0f, 0.0f, 0.0f});
    const Vec3 forward = yaw.transform_direction(Vec3{0.0f, 0.0f, -1.0f});
    CHECK(near(-1.0f, forward.x));
    CHECK(near(0.0f, forward.y));
    CHECK(near(0.0f, forward.z));
}

void behaviour_model_kind_test() {
    const auto parsed =
        MapFile::parse(ByteSpan{build_named_mesh_map("WRECK")});
    CHECK(parsed.has_value());
    if (!parsed || parsed->entities().empty()) {
        return;
    }
    const MapEntity& base = parsed->entities().at(0);
    const TransfrmPrs empty;
    const std::set<int> none;

    const auto kind_of_act = [&](int act) {
        MapEntity e = base;
        e.act_type = act;
        return BehaviourModel::kind_of(*parsed, e, empty, none);
    };

    CHECK(kind_of_act(0x00) == NodeKind::None);
    CHECK(kind_of_act(0x41) == NodeKind::Mover);
    CHECK(kind_of_act(0x18) == NodeKind::Destructible);
    CHECK(kind_of_act(0xEF) == NodeKind::Trigger);
    CHECK(kind_of_act(0xF0) == NodeKind::Exit);
    CHECK(kind_of_act(0xEE) == NodeKind::SoundLoop);
    CHECK(kind_of_act(0xED) == NodeKind::Voice);
    CHECK(kind_of_act(0xDB) == NodeKind::SoundCue);
    CHECK(kind_of_act(0x1C) == NodeKind::Message);
    CHECK(kind_of_act(0x26) == NodeKind::Objective);
    CHECK(kind_of_act(0x2B) == NodeKind::Objective);
    CHECK(kind_of_act(0x60) == NodeKind::Raw);
    CHECK(kind_of_act(0xFF) == NodeKind::None);

    // A targeted record (a chain reaches it) is raw even with a spent act.
    std::set<int> targeted{base.file_offset};
    MapEntity spent = base;
    spent.act_type = 0xFF;
    CHECK(BehaviourModel::kind_of(*parsed, spent, empty, targeted) ==
          NodeKind::Raw);

    // A placement marker is never a node.
    MapEntity marker;
    marker.marker_type = 0;
    marker.act_type = 0xF0;
    CHECK(BehaviourModel::kind_of(*parsed, marker, empty, none) ==
          NodeKind::None);

    // Hit points or the hit/death bits make a mesh damageable.
    MapEntity tough = base;
    tough.hit_points = 100;
    CHECK(BehaviourModel::kind_of(*parsed, tough, empty, none) ==
          NodeKind::Damageable);
    CHECK(BehaviourModel::is_dynamic(*parsed, tough, empty));
    MapEntity hurt = base;
    hurt.state_byte = 2;
    CHECK(BehaviourModel::kind_of(*parsed, hurt, empty, none) ==
          NodeKind::Damageable);
    CHECK(BehaviourModel::is_dynamic(*parsed, hurt, empty));
    CHECK(!BehaviourModel::is_dynamic(*parsed, base, empty));

    // A wall switch: a 0xEF gate with state bit 3.
    MapEntity switch_entity = base;
    switch_entity.act_type = 0xEF;
    switch_entity.state_byte = 0x08;
    CHECK(BehaviourModel::is_switch(switch_entity));
    CHECK(BehaviourModel::is_dynamic(*parsed, switch_entity, empty));
    switch_entity.state_byte = 0;
    CHECK(!BehaviourModel::is_switch(switch_entity));
    CHECK_EQ(0x400, BehaviourModel::switch_turn);
}

void behaviour_model_stages_test() {
    const auto parsed =
        MapFile::parse(ByteSpan{build_named_mesh_map("WRECK")});
    CHECK(parsed.has_value());
    if (!parsed || parsed->entities().empty()) {
        return;
    }
    const MapEntity& e = parsed->entities().at(0);
    const std::string text =
        "[object0]\nname = Wreck\ntype = 2\nframes = 2\n"
        "frame0 = wreck0\nframe1 = wreck1\n";
    const TransfrmPrs transfrm = TransfrmPrs::parse(span(text));

    CHECK(BehaviourModel::has_stages(*parsed, e, transfrm));
    const std::vector<std::string> meshes =
        BehaviourModel::stage_meshes(*parsed, e, transfrm);
    CHECK(meshes == std::vector<std::string>({"WRECK0", "WRECK1"}));

    const TransfrmPrs empty;
    CHECK(!BehaviourModel::has_stages(*parsed, e, empty));
    CHECK(BehaviourModel::stage_meshes(*parsed, e, empty) ==
          std::vector<std::string>({"WRECK"}));
}

class CountingListener : public BehaviourListener {
public:
    void sound(int source, int sound_id, const retroeng::Vec3& at) override {
        (void)source;
        (void)sound_id;
        (void)at;
        ++sounds;
    }
    void objective(int source, int index, int left,
                   const std::string& text) override {
        (void)source;
        (void)index;
        (void)left;
        (void)text;
        ++objectives;
    }
    void mission_complete() override { ++completed; }

    int sounds = 0;
    int objectives = 0;
    int completed = 0;
};

void effect_log_test() {
    CountingListener next;
    EffectLog log(&next);
    log.sound(0x123, 40, Vec3{});
    log.voice(1, 7, Vec3{});
    log.loop_start(1, 95, Vec3{});
    log.hint(2, 2, "text");
    log.objective(3, 0, 4, "text");
    log.mission_complete();
    log.mission_failed(4);
    log.exit(ExitRequest{5, 214, 0});
    log.exit(ExitRequest{6, 0, 3});
    log.mover_start(0x78f7, MoverFamily::Slide, 0, -128.0f, 70.0f);
    log.mover_start(1, MoverFamily::Slide5F, 2, 2048.0f, 695.2f);
    log.spin(0x42);
    log.stage(0x10, 2, 3);
    log.demolish(0x10, 50.0f);
    log.light(0x20, "flicker", true, 100, true);
    log.light(0x20, "flicker", true, 100, false);
    log.water(5, -170.0f, false);
    log.water(5, 140.0f, false);
    log.water(5, 7.6f, true);
    log.spawn(0x33, 4);
    log.path_start(0x44);
    log.path_end(0x44);

    const std::vector<std::string> expected{
        "snd40",
        "voice7",
        "loop95",
        "hint2",
        "obj0",
        "fail",
        "exit214/0",
        "exitback/3",
        "move@078f7:slideX-128",
        "move@00001:slide5fZ+2048",
        "spin@00042",
        "break@00010:2",
        "demolish@00010",
        "light_flicker@00020",
        "water+170",
        "water-140",
        "waterabs",
        "spawn@00033",
        "path@00044",
        "path@00044",
    };
    CHECK(log.effects == expected);
    CHECK_EQ(1, next.sounds);
    CHECK_EQ(1, next.objectives);
    CHECK_EQ(1, next.completed);

    // A default listener is a no-op, and drain empties the log.
    EffectLog alone;
    alone.sound(0, 1, Vec3{});
    CHECK_EQ(1u, alone.effects.size());
    CHECK_EQ(1u, alone.drain().size());
    CHECK(alone.effects.empty());
}

class FixedPoses : public EntityPoses {
public:
    bool try_get_pose(int offset, EntityPose& pose) const override {
        const auto it = poses.find(offset);
        if (it == poses.end()) {
            return false;
        }
        pose = it->second;
        return true;
    }

    std::map<int, EntityPose> poses;
};

void dynamic_colliders_test() {
    const Triangle near_triangle{Vec3{0.0f, 0.0f, 0.0f},
                                 Vec3{10.0f, 0.0f, 0.0f},
                                 Vec3{0.0f, 0.0f, 10.0f}, 7};
    const Triangle far_triangle{Vec3{500.0f, 0.0f, 0.0f},
                                Vec3{510.0f, 0.0f, 0.0f},
                                Vec3{500.0f, 0.0f, 10.0f}, 8};

    DynamicColliders empty;
    CHECK_EQ(0, empty.count());
    CHECK(empty.bounds().is_empty());

    DynamicColliders bodies;
    bodies.add(7, {{near_triangle}});
    bodies.add(8, {{far_triangle}, {near_triangle}});
    CHECK_EQ(2, bodies.count());
    const Box all = bodies.bounds();
    CHECK(near(0.0f, all.min.x));
    CHECK(near(510.0f, all.max.x));

    std::vector<Triangle> into;
    bodies.gather(Box{{-1.0f, -1.0f, -1.0f}, {11.0f, 1.0f, 11.0f}}, into);
    CHECK_EQ(1u, into.size());
    for (const Triangle& t : into) {
        CHECK(near(0.0f, t.a.x));
    }

    // A moved body: the triangles come out transformed.
    FixedPoses poses;
    poses.poses[7] =
        EntityPose{Mat4::create_translation(Vec3{50.0f, 0.0f, 0.0f}), 0,
                   true, true};
    DynamicColliders moved(&poses);
    moved.add(7, {{near_triangle}});
    into.clear();
    moved.gather(Box{{45.0f, -1.0f, -1.0f}, {65.0f, 1.0f, 15.0f}}, into);
    CHECK_EQ(1u, into.size());
    if (!into.empty()) {
        CHECK(near(50.0f, into[0].a.x));
        CHECK_EQ(7, into[0].owner);
    }

    // The pose picks the stage.
    DynamicColliders staged(&poses);
    staged.add(7, {{near_triangle}, {far_triangle}});
    poses.poses[7] = EntityPose{Mat4::identity(), 1, true, true};
    into.clear();
    staged.gather(Box{{-1000.0f, -1.0f, -1000.0f},
                      {1000.0f, 1.0f, 1000.0f}},
                  into);
    CHECK_EQ(1u, into.size());
    if (!into.empty()) {
        CHECK(near(500.0f, into[0].a.x));
    }

    // Not solid: no collision, though the body stays.
    poses.poses[7] = EntityPose{Mat4::identity(), 0, true, false};
    into.clear();
    staged.gather(Box{{-1000.0f, -1.0f, -1000.0f},
                      {1000.0f, 1.0f, 1000.0f}},
                  into);
    CHECK(into.empty());
    CHECK_EQ(1, staged.count());
    poses.poses.erase(7);

    // The box around moved corners.
    const Box unit{{0.0f, 0.0f, 0.0f}, {10.0f, 10.0f, 10.0f}};
    const Box shifted = DynamicColliders::transform(
        unit, Mat4::create_translation(Vec3{5.0f, 6.0f, 7.0f}));
    CHECK(near(5.0f, shifted.min.x));
    CHECK(near(6.0f, shifted.min.y));
    CHECK(near(7.0f, shifted.min.z));
    CHECK(near(15.0f, shifted.max.x));
    CHECK(near(16.0f, shifted.max.y));
    CHECK(near(17.0f, shifted.max.z));
    const Box nothing =
        DynamicColliders::transform(Box::empty(), Mat4::identity());
    CHECK(nothing.is_empty());
}

void behaviour_snapshot_test() {
    BehaviourSnapshot snapshot;
    snapshot.records.push_back(RecordBytes{0x1000, 1, 0x18, 0x2000});
    snapshot.hit_points.push_back(HitPointSnapshot{0x1000, 40.0f});
    snapshot.spent = {0x1000, 0x2000};
    snapshot.cue_spent = {0x3000};
    snapshot.hidden = {0x4000};
    snapshot.no_collide = {0x5000};
    snapshot.movers.push_back(MoverSnapshot{0x1000, 0.5f, 1.0f, true});
    snapshot.triggers.push_back(TriggerSnapshot{0x1000, true, false, true});
    snapshot.doorways.push_back(DoorwaySnapshot{0x2000, true});
    snapshot.wrecks.push_back(WreckSnapshot{0x1000, 2, 3.5f});
    snapshot.lights.push_back(LightSnapshot{0x1000, 3, 96, true, false, true});
    snapshot.light_clock = 0.25f;
    PathVehicleSnapshot vehicle;
    vehicle.id = 0x7000;
    vehicle.target = 0x7100;
    vehicle.speed = 12.0f;
    snapshot.paths.push_back(vehicle);
    snapshot.turned = {0x2000};

    CHECK(snapshot.records[0] == (RecordBytes{0x1000, 1, 0x18, 0x2000}));
    CHECK(!(snapshot.records[0] == (RecordBytes{0x1000, 0, 0x18, 0x2000})));
    CHECK(snapshot.hit_points[0] == (HitPointSnapshot{0x1000, 40.0f}));
    CHECK(snapshot.movers[0] == (MoverSnapshot{0x1000, 0.5f, 1.0f, true}));
    CHECK(!(snapshot.movers[0] == (MoverSnapshot{0x1000, 0.5f, -1.0f, true})));
    CHECK(snapshot.triggers[0] ==
          (TriggerSnapshot{0x1000, true, false, true}));
    CHECK(snapshot.doorways[0] == (DoorwaySnapshot{0x2000, true}));
    CHECK(snapshot.wrecks[0] == (WreckSnapshot{0x1000, 2, 3.5f}));
    CHECK(snapshot.lights[0] ==
          (LightSnapshot{0x1000, 3, 96, true, false, true}));
    CHECK_EQ(static_cast<std::size_t>(1), snapshot.paths.size());
    CHECK(snapshot.paths[0] == vehicle);
    CHECK_EQ(static_cast<std::size_t>(2), snapshot.spent.size());
    CHECK_EQ(0x2000, snapshot.spent[1]);
    CHECK_EQ(0x2000, snapshot.turned[0]);
}

/// A one-cell map holding `entities` (the same fixture the enemy tests use).
std::optional<MapFile> level_map(const std::vector<MapEntity>& entities,
                                 const std::optional<std::vector<std::string>>&
                                     names = std::nullopt) {
    Bytes bytes;
    bytes.u32(0).u32(1).u32(1).u32(MapFile::grid_offset).u32(0xFFFFFFFF);
    bytes.ascii("TEST").zeros(MapFile::name_length - 4);
    bytes.pad_to(MapFile::defaults_head_offset).u32(0).zeros(4).u32(0);
    bytes.pad_to(MapFile::grid_offset).u32(0);
    const std::optional<MapFile> parsed = MapFile::parse(bytes);
    if (!parsed) {
        return std::nullopt;
    }
    return parsed->with(entities, names);
}

/// A variant-1 mesh record.
MapEntity level_mesh(int offset, int act, int state, int link = 0,
                     int hp = 0) {
    MapEntity e;
    e.file_offset = offset;
    e.flags = 1;
    e.act_type = act;
    e.state_byte = state;
    e.link_next = link;
    e.hit_points = hp;
    return e;
}

/// A variant-2 light record.
MapEntity level_light(int offset, int act, int state, int enable,
                      int intensity) {
    MapEntity e;
    e.file_offset = offset;
    e.flags = 2;
    e.act_type = act;
    e.state_byte = state;
    e.link_next = 0;
    e.light_enable = enable;
    e.light_intensity = intensity;
    return e;
}

/// A variant-1 doorway: param16 is the map to load, param8 the marker set.
MapEntity level_exit(int offset, int target_map, int marker, int state = 0) {
    MapEntity e = level_mesh(offset, ActRules::exit_act, state);
    e.param16 = target_map;
    e.param8 = marker;
    return e;
}

/// Records what the behaviour does, for the level tests.
class LevelListener : public BehaviourListener {
public:
    struct LightCall {
        std::string op;
        bool on = false;
        int intensity = 0;
        bool announce = false;
    };

    void sound(int source, int sound_id, const Vec3& at) override {
        (void)source;
        (void)at;
        ++sounds;
        last_sound = sound_id;
    }
    void exit(const ExitRequest& request) override { exits.push_back(request); }
    void mover_start(int source, MoverFamily family, int axis, float travel,
                     float speed) override {
        (void)source;
        (void)family;
        (void)axis;
        (void)speed;
        ++mover_starts;
        last_travel = travel;
    }
    void mover_stop(int source) override {
        (void)source;
        ++mover_stops;
    }
    void stage(int source, int stage, int stages) override {
        (void)source;
        ++stages_seen;
        last_stage = stage;
        last_stages = stages;
    }
    void destroyed(const DestroyEvent& event) override {
        destroyed_events.push_back(event);
    }
    void light(int source, const std::string& op, bool on, int intensity,
               bool announce) override {
        (void)source;
        light_calls.push_back(LightCall{op, on, intensity, announce});
    }
    void pad(int source) override {
        (void)source;
        ++pads;
    }
    void objective(int source, int index, int left,
                   const std::string& text) override {
        (void)source;
        (void)text;
        ++objectives;
        last_index = index;
        last_left = left;
    }
    void mission_complete() override { ++completed; }
    void mission_failed(int source) override {
        (void)source;
        ++failed;
    }

    int sounds = 0;
    int last_sound = -1;
    int mover_starts = 0;
    int mover_stops = 0;
    float last_travel = 0.0f;
    int stages_seen = 0;
    int last_stage = 0;
    int last_stages = 0;
    int pads = 0;
    int objectives = 0;
    int last_index = -1;
    int last_left = -1;
    int completed = 0;
    int failed = 0;
    std::vector<ExitRequest> exits;
    std::vector<DestroyEvent> destroyed_events;
    std::vector<LightCall> light_calls;
};

void level_behaviour_gate_chain_test() {
    const auto map = level_map({
        level_mesh(0x3000, ActRules::prox_gate, 0x01, 0x4000),
        level_mesh(0x4000, 0, 0, 0x5000),
        level_mesh(0x5000, 0, 0),
    });
    CHECK(map.has_value());
    if (!map) {
        return;
    }

    LevelListener listener;
    MissionProgress mission(0);
    const TransfrmPrs transfrm;
    LevelBehaviour behaviour(*map, transfrm, mission, &listener);

    CHECK_EQ(1u, behaviour.triggers().size());
    if (behaviour.triggers().empty()) {
        return;
    }
    CHECK_EQ(0x3000, behaviour.triggers()[0]);
    CHECK_EQ(NodeKind::Trigger, behaviour.kind_of(0x3000));

    CHECK(behaviour.prox_use(0x3000, Vec3{}, true));
    CHECK_EQ(1, behaviour.state(0x3000));
    CHECK_EQ(1, behaviour.state(0x4000));
    CHECK_EQ(1, behaviour.state(0x5000));
    CHECK_EQ(NodeKind::Raw, behaviour.kind_of(0x4000));
}

/// `e` moved `x` units east of the origin.
MapEntity east(MapEntity e, int x) {
    e.x = x;
    return e;
}

/// An 0xEF gate `x` units east of the origin linked to `offset` + 0x100, a
/// plain record that shows each walk of its chain.
std::vector<MapEntity> gate(int offset, int state, int x) {
    return {east(level_mesh(offset, ActRules::prox_gate, state, offset + 0x100),
                 x),
            level_mesh(offset + 0x100, 0, 0)};
}

/// A named wall button (0xEF, state bit 8), enabled, as gate() makes it.
std::vector<MapEntity> wall_button(int offset, int x) {
    std::vector<MapEntity> records = gate(offset, 0x09, x);
    records[0].name_index = 0;
    return records;
}

/// The records of `parts`, one map.
std::optional<MapFile> gate_map(
    const std::vector<std::vector<MapEntity>>& parts) {
    std::vector<MapEntity> all;
    for (const auto& part : parts) {
        all.insert(all.end(), part.begin(), part.end());
    }
    return level_map(all, std::vector<std::string>{"SWITCH"});
}

/// True when the chain of the gate at `offset` was walked.
bool walked(const LevelBehaviour& behaviour, int offset) {
    return behaviour.enabled(offset + 0x100);
}

/// One tick with the use key down, the eye at the origin.
void press_use(LevelBehaviour& behaviour) {
    PlayerProbe probe;
    probe.use_pressed = true;
    behaviour.tick(1.0f / 60.0f, probe);
}

/// The use key fires every 0xEF gate within 60 of him, the wall buttons
/// too, and none farther, crosshair or not (v1.01 0x13868d).
void use_fires_gates_in_reach_test() {
    const auto map = gate_map({wall_button(0x3000, 40),
                               wall_button(0x4000, -50),
                               wall_button(0x5000, 300)});
    REQUIRE(map.has_value());
    LevelListener listener;
    MissionProgress mission(0);
    const TransfrmPrs transfrm;
    LevelBehaviour behaviour(*map, transfrm, mission, &listener);

    press_use(behaviour);
    CHECK(walked(behaviour, 0x3000));
    CHECK(walked(behaviour, 0x4000));
    CHECK(!walked(behaviour, 0x5000));
}

/// An 0xEF gate answers the use key within 60 of his eye, no more
/// (v1.01 0x1386c0).
void gate_radius_test() {
    const auto map = gate_map({gate(0x3000, 0x01, 55), gate(0x4000, 0x01, -70)});
    REQUIRE(map.has_value());
    LevelListener listener;
    MissionProgress mission(0);
    const TransfrmPrs transfrm;
    LevelBehaviour behaviour(*map, transfrm, mission, &listener);

    press_use(behaviour);
    CHECK(walked(behaviour, 0x3000));
    CHECK(!walked(behaviour, 0x4000));
}

/// Use reaches only the 0xEF gates whose state & 6 is 0 or 6: a prop or a
/// gate that opens by a hit (state bit 2, ObjHit v1.01 0x139819) ignores
/// it (0x138696).
void use_skips_shot_props_test() {
    std::vector<MapEntity> prop = gate(0x3000, 0x02, 30);
    prop[0].act_type = 0;
    const auto map =
        gate_map({prop, gate(0x4000, 0x03, 30), gate(0x5000, 0x05, 30)});
    REQUIRE(map.has_value());
    LevelListener listener;
    MissionProgress mission(0);
    const TransfrmPrs transfrm;
    LevelBehaviour behaviour(*map, transfrm, mission, &listener);

    press_use(behaviour);
    CHECK(!walked(behaviour, 0x3000));
    CHECK(!behaviour.prox_use(0x4000, Vec3{30.0f, 0.0f, 0.0f}));
    CHECK(!walked(behaviour, 0x4000));
    press_use(behaviour);
    CHECK(!walked(behaviour, 0x5000));
}

void level_behaviour_pad_test() {
    const auto map = level_map({
        level_mesh(0x3000, 0, ActRules::pad_bit, 0x4000),
        level_mesh(0x4000, 0, 0),
    });
    CHECK(map.has_value());
    if (!map) {
        return;
    }

    LevelListener listener;
    MissionProgress mission(0);
    const TransfrmPrs transfrm;
    LevelBehaviour behaviour(*map, transfrm, mission, &listener);

    behaviour.walk_on(0x3000);
    // The bit clears, then the chain's own flip raises the pad's own bit 0.
    CHECK_EQ(1, behaviour.state(0x3000));
    CHECK_EQ(1, behaviour.state(0x4000));
    CHECK_EQ(1, listener.pads);

    // The bit is down now: standing again does nothing.
    behaviour.walk_on(0x3000);
    CHECK_EQ(1, listener.pads);

    // The tick walks the pad the feet stand on (floor owner >= grid offset).
    const auto second = level_map({
        level_mesh(0x3000, 0, ActRules::pad_bit, 0x4000),
        level_mesh(0x4000, 0, 0),
    });
    CHECK(second.has_value());
    if (!second) {
        return;
    }
    LevelListener ticked;
    MissionProgress ticked_mission(0);
    LevelBehaviour other(*second, transfrm, ticked_mission, &ticked);
    PlayerProbe probe;
    probe.floor_owner = 0x3000;
    other.tick(1.0f / 60.0f, probe);
    CHECK_EQ(1, ticked.pads);
    CHECK_EQ(1, other.state(0x4000));
}

void level_behaviour_exit_test() {
    // A doorway with a gate linked to it.
    const auto map = level_map(
        {level_exit(0x3000, 214, 7),
         level_mesh(0x4000, ActRules::prox_gate, 0x01, 0x3000)});
    CHECK(map.has_value());
    if (!map) {
        return;
    }

    LevelListener listener;
    MissionProgress mission(0);
    const TransfrmPrs transfrm;
    LevelBehaviour behaviour(*map, transfrm, mission, &listener);

    // The feet on it and the key: nothing (0x138081 runs on the enable bit
    // its chain sets, dispatch 0x139e98).
    PlayerProbe probe;
    probe.eye = Vec3{100.0f, 0.0f, 0.0f};
    behaviour.tick(1.0f / 60.0f, probe);
    CHECK_EQ(0, behaviour.state(0x3000));
    probe.use_pressed = true;
    behaviour.tick(1.0f / 60.0f, probe);
    CHECK(!behaviour.exit_taken());

    // The gate's chain takes it.
    CHECK(behaviour.prox_use(0x4000, Vec3{}));
    probe.use_pressed = false;
    behaviour.tick(1.0f / 60.0f, probe);
    CHECK(behaviour.exit_taken());
    CHECK_EQ(0, behaviour.state(0x3000));
    CHECK_EQ(1u, listener.exits.size());
    if (!listener.exits.empty()) {
        CHECK_EQ(0x3000, listener.exits[0].source);
        CHECK_EQ(214, listener.exits[0].target_map);
        CHECK_EQ(7, listener.exits[0].marker_set);
    }
    CHECK(behaviour.pending_exit().has_value());
    if (behaviour.pending_exit()) {
        CHECK_EQ(214, behaviour.pending_exit()->target_map);
    }

    behaviour.exit_refused();
    CHECK(!behaviour.exit_taken());
    CHECK(!behaviour.pending_exit().has_value());
}

void level_behaviour_mover_test() {
    const auto map = level_map({level_mesh(0x3000, 0x3F, 1)});
    CHECK(map.has_value());
    if (!map) {
        return;
    }

    LevelListener listener;
    MissionProgress mission(0);
    const TransfrmPrs transfrm;
    LevelBehaviour behaviour(*map, transfrm, mission, &listener);

    CHECK_EQ(NodeKind::Mover, behaviour.kind_of(0x3000));
    CHECK(behaviour.is_dynamic(*map->try_get_entity_at(0x3000)));
    const MoverTravel start = behaviour.mover_progress(0x3000);
    CHECK(near(0.0f, start.progress));
    CHECK(near(64.0f, start.span));
    CHECK(near(1.0f, start.dir));

    PlayerProbe probe;
    probe.floor_owner = 0x3000;
    const Vec3 carry = behaviour.tick(0.5f, probe);
    CHECK(near(35.0f, carry.x));
    CHECK(near(0.0f, carry.y));
    CHECK(near(35.0f, behaviour.mover_progress(0x3000).progress));
    CHECK(behaviour.mover_running(0x3000));
    CHECK_EQ(1, listener.mover_starts);
    CHECK(near(64.0f, listener.last_travel));
    EntityPose pose;
    CHECK(behaviour.try_get_pose(0x3000, pose));
    CHECK(near(35.0f, pose.delta.transform_point(Vec3{}).x));

    // Render interpolation: the mover is drawn between the tick it came from
    // (0) and this one (35); alpha 1 is the tick's own place.
    EntityPose drawn;
    CHECK(behaviour.try_get_pose(0x3000, 0.5f, drawn));
    CHECK(near(17.5f, drawn.delta.transform_point(Vec3{}).x));
    CHECK(behaviour.try_get_pose(0x3000, 0.0f, drawn));
    CHECK(near(0.0f, drawn.delta.transform_point(Vec3{}).x));
    CHECK(behaviour.try_get_pose(0x3000, 1.0f, drawn));
    CHECK(near(35.0f, drawn.delta.transform_point(Vec3{}).x));

    const Vec3 second = behaviour.tick(0.5f, probe);
    CHECK(near(29.0f, second.x));
    // The next tick glides from 35 to 64 (where it arrived and turned).
    CHECK(behaviour.try_get_pose(0x3000, 0.5f, drawn));
    CHECK(near(49.5f, drawn.delta.transform_point(Vec3{}).x));
    CHECK(near(64.0f, behaviour.mover_progress(0x3000).progress));
    CHECK(near(-1.0f, behaviour.mover_progress(0x3000).dir));
    CHECK(!behaviour.mover_running(0x3000));
    CHECK_EQ(0, behaviour.state(0x3000));  // arrived: self-disable
    CHECK_EQ(1, listener.mover_stops);
}

void level_behaviour_light_test() {
    const auto map = level_map(
        {level_light(0x3000, ActRules::light_toggle, 1, 100, 50)});
    CHECK(map.has_value());
    if (!map) {
        return;
    }

    LevelListener listener;
    MissionProgress mission(0);
    const TransfrmPrs transfrm;
    LevelBehaviour behaviour(*map, transfrm, mission, &listener);

    CHECK(behaviour.has_light(0x3000));
    CHECK(!behaviour.has_light(0x4000));
    CHECK_EQ(-1, behaviour.light_intensity(0x4000));
    CHECK_EQ(50, behaviour.light_intensity(0x3000));
    CHECK(behaviour.light_on(0x3000));

    PlayerProbe probe;
    behaviour.tick(0.1f, probe);
    CHECK_EQ(0, behaviour.state(0x3000));
    CHECK(!behaviour.light_on(0x3000));
    CHECK_EQ(1u, listener.light_calls.size());
    if (!listener.light_calls.empty()) {
        CHECK(listener.light_calls[0].op == "toggle");
        CHECK(!listener.light_calls[0].on);
        CHECK_EQ(50, listener.light_calls[0].intensity);
        CHECK(listener.light_calls[0].announce);
    }

    behaviour.tick(0.1f, probe);  // off: nothing further
    CHECK_EQ(1u, listener.light_calls.size());
}

void level_behaviour_chain_watch_test() {
    const auto map = level_map({
        level_mesh(0x3000, ActRules::prox_chain_a, 1, 0x4000),
        level_mesh(0x4000, 0, 0),
    });
    CHECK(map.has_value());
    if (!map) {
        return;
    }

    LevelListener listener;
    MissionProgress mission(0);
    const TransfrmPrs transfrm;
    LevelBehaviour behaviour(*map, transfrm, mission, &listener);

    PlayerProbe probe;
    probe.eye = Vec3{};  // inside the 256-unit chain
    behaviour.tick(1.0f / 60.0f, probe);
    CHECK_EQ(0, behaviour.state(0x3000));  // a chain clears its own bit
    CHECK_EQ(1, behaviour.state(0x4000));

    BehaviourSnapshot snapshot = behaviour.snapshot();
    CHECK_EQ(1u, snapshot.triggers.size());
    if (!snapshot.triggers.empty()) {
        CHECK(snapshot.triggers[0].latched);
    }

    // Off, the chain is not watched: walking out changes nothing.
    probe.eye = Vec3{1000.0f, 0.0f, 0.0f};
    behaviour.tick(1.0f / 60.0f, probe);
    CHECK_EQ(1, behaviour.state(0x4000));
    snapshot = behaviour.snapshot();
    if (!snapshot.triggers.empty()) {
        CHECK(snapshot.triggers[0].latched);
    }
}

void level_behaviour_hit_test() {
    MapEntity mesh = level_mesh(0x3000, 0, 0, 0, 10);
    skynet::formats::MapLinkRecord link;
    link.destroy_type = 3;
    link.destroy_param = 7;
    mesh.link = link;

    const auto map = level_map({mesh});
    CHECK(map.has_value());
    if (!map) {
        return;
    }

    LevelListener listener;
    MissionProgress mission(0);
    const TransfrmPrs transfrm;
    LevelBehaviour behaviour(*map, transfrm, mission, &listener);

    CHECK_EQ(NodeKind::Damageable, behaviour.kind_of(0x3000));
    CHECK(behaviour.is_damageable(0x3000));
    CHECK(near(10.0f, behaviour.hp(0x3000)));

    CHECK(behaviour.hit(0x3000, 4.0f));
    CHECK(near(6.0f, behaviour.hp(0x3000)));
    CHECK(!behaviour.spent(0x3000));

    CHECK(behaviour.hit(0x3000, 6.0f));
    CHECK(near(0.0f, behaviour.hp(0x3000)));
    CHECK(behaviour.spent(0x3000));
    CHECK(!behaviour.is_damageable(0x3000));
    CHECK_EQ(1u, listener.destroyed_events.size());
    if (!listener.destroyed_events.empty()) {
        CHECK_EQ(3, listener.destroyed_events[0].destroy_type);
        CHECK_EQ(7, listener.destroyed_events[0].destroy_param);
        CHECK(listener.destroyed_events[0].removed);
    }

    EntityPose pose;
    CHECK(behaviour.try_get_pose(0x3000, pose));
    CHECK(!pose.visible);
    CHECK(!pose.solid);

    CHECK(!behaviour.hit(0x3000, 1.0f));  // gone: nothing answers
}

void level_behaviour_wreck_test() {
    const std::string text =
        "[object0]\nname = Wreck\ntype = 2\nframes = 2\n"
        "frame0 = wreck0\nframe1 = wreck1\n";
    const TransfrmPrs transfrm = TransfrmPrs::parse(span(text));
    CHECK_EQ(static_cast<std::size_t>(2), transfrm.stages_of("WRECK").size());

    MapEntity wreck = level_mesh(0x3000, ActRules::destruct_ramp, 0x06);
    wreck.name_index = 0;
    const auto map =
        level_map({wreck}, std::vector<std::string>{"WRECK"});
    CHECK(map.has_value());
    if (!map) {
        return;
    }

    LevelListener listener;
    MissionProgress mission(0);
    LevelBehaviour behaviour(*map, transfrm, mission, &listener);
    CHECK_EQ(NodeKind::Destructible, behaviour.kind_of(0x3000));
    CHECK_EQ(0, behaviour.stage_of(0x3000));

    // A stage on: the counter takes 16, the last stage is the end.
    CHECK(behaviour.hit(0x3000, 1.0f));
    CHECK_EQ(1, behaviour.stage_of(0x3000));
    CHECK_EQ(1, listener.stages_seen);
    CHECK_EQ(1, listener.last_stage);
    CHECK_EQ(2, listener.last_stages);
    CHECK(!behaviour.hit(0x3000, 1.0f));  // already at the last stage

    // A chain breaking it down spends it at its last stage, mesh left standing.
    MapEntity broken = level_mesh(0x3000, ActRules::destruct_ramp, 0x07);
    broken.name_index = 0;
    const auto second =
        level_map({broken}, std::vector<std::string>{"WRECK"});
    CHECK(second.has_value());
    if (!second) {
        return;
    }
    LevelListener second_listener;
    MissionProgress second_mission(0);
    LevelBehaviour other(*second, transfrm, second_mission, &second_listener);
    PlayerProbe probe;
    other.tick(1.0f / 60.0f, probe);
    CHECK(other.spent(0x3000));
    CHECK_EQ(1, other.stage_of(0x3000));
    CHECK_EQ(1u, second_listener.destroyed_events.size());
    if (!second_listener.destroyed_events.empty()) {
        CHECK(!second_listener.destroyed_events[0].removed);
    }
    // The last stage stands and collides (MAP.239's dance floor, #71).
    EntityPose pose;
    CHECK(other.try_get_pose(0x3000, pose));
    CHECK(pose.visible);
    CHECK(pose.solid);

    // ObjHit (0x139819) runs ObjFlipLink over the wreck's chain on every hit:
    // a cue linked from a stage-per-hit wreck sounds each time.
    MapEntity linked = level_mesh(0x3000, ActRules::destruct_stage, 0x06,
                                  0x4000);
    linked.name_index = 0;
    const auto third = level_map({linked, level_mesh(0x4000, 0xDB, 0)},
                                 std::vector<std::string>{"WRECK"});
    CHECK(third.has_value());
    if (!third) {
        return;
    }
    LevelListener third_listener;
    MissionProgress third_mission(0);
    LevelBehaviour chained(*third, transfrm, third_mission, &third_listener);
    CHECK(chained.hit(0x3000, 1.0f));
    CHECK_EQ(1, chained.stage_of(0x3000));
    CHECK_EQ(1, third_listener.sounds);

    // State 4 (0x139819): only the hit that runs the hit points out steps it.
    MapEntity tough = level_mesh(0x3000, ActRules::destruct_stage, 0x04, 0, 10);
    tough.name_index = 0;
    const auto fourth =
        level_map({tough}, std::vector<std::string>{"WRECK"});
    REQUIRE(fourth.has_value());
    LevelListener fourth_listener;
    MissionProgress fourth_mission(0);
    LevelBehaviour hard(*fourth, transfrm, fourth_mission, &fourth_listener);
    hard.hit(0x3000, 1.0f);
    CHECK_EQ(0, hard.stage_of(0x3000));
    hard.hit(0x3000, 9.0f);
    CHECK_EQ(1, hard.stage_of(0x3000));
}

/// a proximity chain (0x138223) flips on every tick its bit is set
/// and he is in reach; no enter edge. Enabled with him inside, it fires.
void level_behaviour_chain_inside_test() {
    const auto map = level_map({
        level_mesh(0x3000, ActRules::prox_chain_a, 1, 0x4000),
        level_mesh(0x4000, 0, 0),
    });
    REQUIRE(map.has_value());

    LevelListener listener;
    MissionProgress mission(0);
    const TransfrmPrs transfrm;
    LevelBehaviour behaviour(*map, transfrm, mission, &listener);
    behaviour.start(Vec3{}, Vec3{});

    PlayerProbe probe;
    probe.eye = Vec3{};
    behaviour.tick(1.0f / 60.0f, probe);
    CHECK_EQ(0, behaviour.state(0x3000));
    CHECK_EQ(1, behaviour.state(0x4000));
}

/// a fade (0x137f47 / 0x137f72) steps I by (I * (id - 12) * 64 +
/// 0x80) >> 8; down it can go below zero.
void level_behaviour_light_fade_test() {
    const auto map = level_map({
        level_light(0x3000, 0x11, 1, 100, 100),
        level_light(0x4000, 0x0D, 1, 100, 10),
    });
    REQUIRE(map.has_value());

    LevelListener listener;
    MissionProgress mission(0);
    const TransfrmPrs transfrm;
    LevelBehaviour behaviour(*map, transfrm, mission, &listener);
    PlayerProbe probe;
    behaviour.tick(0.1f, probe);
    CHECK_EQ(-25, behaviour.light_intensity(0x3000));
    CHECK_EQ(13, behaviour.light_intensity(0x4000));
}

/// a strobe (0x137f3b) toggles once a DOS frame.
void level_behaviour_strobe_rate_test() {
    const auto map = level_map(
        {level_light(0x3000, ActRules::light_strobe, 1, 100, 50)});
    REQUIRE(map.has_value());

    LevelListener listener;
    MissionProgress mission(0);
    const TransfrmPrs transfrm;
    LevelBehaviour behaviour(*map, transfrm, mission, &listener);
    PlayerProbe probe;
    for (int i = 0; i < 70; ++i) {
        behaviour.tick(1.0f / 70.0f, probe);
    }
    CHECK_EQ(35u, listener.light_calls.size());
}

/// 0x5F (0x1385a0) falls from rest: speed sqrt(2 g d) on the
/// distance d fallen so far.
void level_behaviour_drop_fall_test() {
    const auto map = level_map({level_mesh(0x4000, 0x5f, 1)});
    REQUIRE(map.has_value());

    LevelListener listener;
    MissionProgress mission(0);
    const TransfrmPrs transfrm;
    LevelBehaviour behaviour(*map, transfrm, mission, &listener);
    PlayerProbe probe;
    for (int i = 0; i < 12; ++i) {
        behaviour.tick(1.0f / 60.0f, probe);
    }
    // 0.2 s: g t^2 / 2 = 7.8 down, not the mean speed's 31.7.
    const float fallen = behaviour.mover_progress(0x4000).progress;
    CHECK(fallen > 4.0f);
    CHECK(fallen < 12.0f);
}

/// Records a shot sets off (ShotTriggerTests): ObjHit (v1.01 0x139819) walks
/// the chain on every hit of a record with state bit 0x02, hit points or not;
/// 0x5F drops a record p6 = 128 straight down the level's Y; a jump moves any
/// record, a sprite too (Bishop's pictures, #59).
void level_behaviour_shot_test() {
    MapEntity block = level_mesh(0x4000, 0x5f, 1);
    block.yaw = 512;  // a turn: the drop still runs down the level's Y
    MapEntity bishop;
    bishop.file_offset = 0x5000;
    bishop.flags = 3;
    bishop.act_type = 0x31;
    const MapEntity button = level_mesh(0x3000, 0, ActRules::hit_flip_bit);
    const auto map = level_map({button, block, bishop});
    CHECK(map.has_value());
    if (!map) {
        return;
    }

    LevelListener listener;
    MissionProgress mission(0);
    const TransfrmPrs transfrm;
    LevelBehaviour behaviour(*map, transfrm, mission, &listener);

    // The shot button: a weapon target, never destroyed.
    CHECK(behaviour.is_damageable(0x3000));
    behaviour.hit(0x3000, 10.0f);
    CHECK(behaviour.is_damageable(0x3000));
    CHECK(listener.destroyed_events.empty());

    CHECK_EQ(NodeKind::Mover, behaviour.kind_of(0x5000));

    // The block falls 128 to the floor and stays.
    PlayerProbe probe;
    probe.floor_owner = 0x4000;
    for (int i = 0; i < 600; ++i) {
        behaviour.tick(1.0f / 60.0f, probe);
    }
    EntityPose pose;
    CHECK(behaviour.try_get_pose(0x4000, pose));
    const Vec3 moved = pose.delta.transform_point(Vec3{});
    CHECK(near(0.0f, moved.x));
    CHECK(near(-128.0f, moved.y));
    CHECK(near(0.0f, moved.z));
}

void level_behaviour_start_test() {
    const auto map = level_map({
        level_mesh(0x3000, ActRules::prox_gate, 0),
        level_exit(0x4000, 0, 0, 1),
        level_mesh(0x5000, 0xDB, 1),
    });
    CHECK(map.has_value());
    if (!map) {
        return;
    }

    LevelListener listener;
    MissionProgress mission(0);
    const TransfrmPrs transfrm;
    LevelBehaviour behaviour(*map, transfrm, mission, &listener);
    behaviour.start(Vec3{}, Vec3{});

    CHECK_EQ(0, behaviour.state(0x4000));  // an armed exit is disarmed
    // The cue ran once and its enable bit is spent; the act stays.
    CHECK_EQ(0, behaviour.state(0x5000));
    CHECK_EQ(0xDB, behaviour.act(0x5000));
    CHECK_EQ(1, listener.sounds);
    CHECK_EQ(40, listener.last_sound);

    const BehaviourSnapshot snapshot = behaviour.snapshot();
    CHECK_EQ(1u, snapshot.triggers.size());
    if (!snapshot.triggers.empty()) {
        CHECK(snapshot.triggers[0].latched);
    }
    CHECK_EQ(1u, snapshot.doorways.size());
    if (!snapshot.doorways.empty()) {
        CHECK(snapshot.doorways[0].touching);
    }
}

void level_behaviour_robot_act_test() {
    const auto map = level_map({level_mesh(0x3000, 0, 0)});
    CHECK(map.has_value());
    if (!map) {
        return;
    }

    LevelListener listener;
    MissionProgress mission(2);
    const TransfrmPrs transfrm;
    LevelBehaviour behaviour(*map, transfrm, mission, &listener);

    behaviour.robot_act(ActRules::objective_first, 0x9000);
    CHECK_EQ(1, listener.objectives);
    CHECK_EQ(0, listener.last_index);
    CHECK_EQ(1, listener.last_left);
    CHECK_EQ(0, listener.completed);
    CHECK_EQ(1, mission.left());

    behaviour.robot_act(ActRules::objective_first + 1, 0x9000);
    CHECK_EQ(2, listener.objectives);
    CHECK_EQ(0, listener.last_left);
    CHECK_EQ(1, listener.completed);

    behaviour.robot_act(ActRules::fail, 0x9000);
    CHECK_EQ(1, listener.failed);
    CHECK(mission.failed());
}

void level_behaviour_snapshot_restore_test() {
    const auto map = level_map({
        level_mesh(0x3000, 0x3F, 1),
        level_mesh(0x4000, ActRules::prox_gate, 0x01, 0x5000),
        level_mesh(0x5000, 0, 0),
    });
    CHECK(map.has_value());
    if (!map) {
        return;
    }

    LevelListener listener;
    MissionProgress mission(0);
    const TransfrmPrs transfrm;
    LevelBehaviour behaviour(*map, transfrm, mission, &listener);

    PlayerProbe probe;
    behaviour.tick(0.5f, probe);
    CHECK(behaviour.prox_use(0x4000, Vec3{}, true));
    behaviour.tick(0.5f, probe);
    CHECK_EQ(0, behaviour.state(0x3000));
    CHECK_EQ(1, behaviour.state(0x4000));
    CHECK_EQ(1, behaviour.state(0x5000));

    const BehaviourSnapshot snapshot = behaviour.snapshot();
    CHECK_EQ(static_cast<std::size_t>(3), snapshot.records.size());
    retroeng::StateHash before;
    behaviour.hash_into(before);

    LevelListener other_listener;
    MissionProgress other_mission(0);
    LevelBehaviour other(*map, transfrm, other_mission, &other_listener);
    other.restore(snapshot);

    CHECK_EQ(1, other.state(0x4000));
    CHECK_EQ(1, other.state(0x5000));
    CHECK(near(64.0f, other.mover_progress(0x3000).progress));
    CHECK(near(-1.0f, other.mover_progress(0x3000).dir));
    CHECK_EQ(3u, other.snapshot().records.size());

    retroeng::StateHash after;
    other.hash_into(after);
    CHECK_EQ(before.value(), after.value());
}

}  // namespace

TEST_SUITE("behaviour") {

TEST_CASE("behaviour: counter takes sections in order test") {
    counter_takes_sections_in_order_test();
}

TEST_CASE("behaviour: hints and failure test") {
    hints_and_failure_test();
}

TEST_CASE("behaviour: snapshot restore and reset test") {
    snapshot_restore_and_reset_test();
}

TEST_CASE("behaviour: zero objectives never complete test") {
    zero_objectives_never_complete_test();
}

TEST_CASE("behaviour: load briefing from archive test") {
    load_briefing_from_archive_test();
}

TEST_CASE("behaviour: load without briefing test") {
    load_without_briefing_test();
}

TEST_CASE("behaviour: load missing map text test") {
    load_missing_map_text_test();
}

TEST_CASE("behaviour: act rules mover params test") {
    act_rules_mover_params_test();
}

TEST_CASE("behaviour: act rules kinds test") {
    act_rules_kinds_test();
}

TEST_CASE("behaviour: behaviour model placement test") {
    behaviour_model_placement_test();
}

TEST_CASE("behaviour: behaviour model kind test") {
    behaviour_model_kind_test();
}

TEST_CASE("behaviour: behaviour model stages test") {
    behaviour_model_stages_test();
}

TEST_CASE("behaviour: effect log test") {
    effect_log_test();
}

TEST_CASE("behaviour: dynamic colliders test") {
    dynamic_colliders_test();
}

TEST_CASE("behaviour: behaviour snapshot test") {
    behaviour_snapshot_test();
}

TEST_CASE("behaviour: level behaviour gate chain test") {
    level_behaviour_gate_chain_test();
}

TEST_CASE("behaviour: use fires gates in reach test") {
    use_fires_gates_in_reach_test();
}

TEST_CASE("behaviour: gate radius test") {
    gate_radius_test();
}

TEST_CASE("behaviour: use skips shot props test") {
    use_skips_shot_props_test();
}

TEST_CASE("behaviour: level behaviour pad test") {
    level_behaviour_pad_test();
}

TEST_CASE("behaviour: level behaviour exit test") {
    level_behaviour_exit_test();
}

TEST_CASE("behaviour: level behaviour mover test") {
    level_behaviour_mover_test();
}

TEST_CASE("behaviour: level behaviour light test") {
    level_behaviour_light_test();
}

TEST_CASE("behaviour: level behaviour chain watch test") {
    level_behaviour_chain_watch_test();
}

TEST_CASE("behaviour: level behaviour hit test") {
    level_behaviour_hit_test();
}

TEST_CASE("behaviour: level behaviour wreck test") {
    level_behaviour_wreck_test();
}

TEST_CASE("behaviour: dos chain inside") {
    level_behaviour_chain_inside_test();
}

TEST_CASE("behaviour: dos light fade") {
    level_behaviour_light_fade_test();
}

TEST_CASE("behaviour: dos strobe rate") {
    level_behaviour_strobe_rate_test();
}

TEST_CASE("behaviour: dos drop fall") {
    level_behaviour_drop_fall_test();
}

TEST_CASE("behaviour: level behaviour shot test") {
    level_behaviour_shot_test();
}

TEST_CASE("behaviour: level behaviour start test") {
    level_behaviour_start_test();
}

TEST_CASE("behaviour: level behaviour robot act test") {
    level_behaviour_robot_act_test();
}

TEST_CASE("behaviour: level behaviour snapshot restore test") {
    level_behaviour_snapshot_restore_test();
}

}  // TEST_SUITE

}  // namespace skynet_tests
