// Port of the C# port's ModelLodTests (the settings, the sidecar and the
// picking; the levels' meshes come with LodMesh).

#include "support/test_support.h"

#include <cmath>
#include <cstdint>
#include <exception>
#include <limits>
#include <memory>
#include <string>
#include <vector>

#include "retroeng/core/animated_model.h"
#include "retroeng/core/gltf.h"
#include "assets/mods/animated_lods.h"
#include "assets/mods/lod_settings.h"
#include "assets/mods/model_replacement.h"

namespace skynet_tests {

using skynet::mods::AnimatedLods;
using skynet::mods::LodSettings;
using skynet::mods::ModelReplacement;
using skynet::mods::LodView;
using skynet::mods::ModelSidecar;

namespace {

template <typename F>
bool throws(F call) {
    try {
        call();
    } catch (const std::exception&) {
        return true;
    }
    return false;
}

LodSettings lod_of(std::string_view json) { return LodSettings::parse(json); }

// The first pick takes the thresholds as they are.
void first_pick_test() {
    const LodSettings settings = LodSettings::defaults();
    CHECK_EQ(0, settings.pick(-1, 0.5f));
    CHECK_EQ(0, settings.pick(-1, 0.25f));
    CHECK_EQ(1, settings.pick(-1, 0.2f));
    CHECK_EQ(1, settings.pick(-1, 0.08f));
    CHECK_EQ(2, settings.pick(-1, 0.05f));
}

// A switch must clear the hysteresis band.
void hysteresis_test() {
    const LodSettings settings = LodSettings::defaults();
    // Level 1 holds until 0.25 * 1.1 = 0.275 going back to 0.
    CHECK_EQ(1, settings.pick(1, 0.26f));
    CHECK_EQ(0, settings.pick(1, 0.28f));
    // Level 0 holds until 0.25 * 0.9 = 0.225 going to 1.
    CHECK_EQ(0, settings.pick(0, 0.23f));
    CHECK_EQ(1, settings.pick(0, 0.22f));
    // Level 1 goes to 2 below 0.08 * 0.9 = 0.072; 2 comes back above 0.088.
    CHECK_EQ(1, settings.pick(1, 0.075f));
    CHECK_EQ(2, settings.pick(1, 0.07f));
    CHECK_EQ(2, settings.pick(2, 0.085f));
    CHECK_EQ(1, settings.pick(2, 0.09f));
    // A jump crosses several levels at once.
    CHECK_EQ(2, settings.pick(0, 0.01f));
    CHECK_EQ(0, settings.pick(2, 0.9f));
}

// No view draws the model itself.
void no_view_test() {
    const LodView none;
    CHECK(none.fraction(retroeng::Vec3::one(), 10.0f) ==
          std::numeric_limits<float>::infinity());
    CHECK_EQ(0, LodSettings::defaults().pick(
                    2, std::numeric_limits<float>::infinity()));
}

// The fraction is the size over the screen height at its distance.
void fraction_test() {
    // 90 degrees: the screen is 2 * distance tall; 10 across at 100 covers
    // 10 / 200.
    const LodView view = LodView::of(retroeng::Vec3::zero(),
                                     3.14159265f / 2.0f);
    const float fraction =
        view.fraction(retroeng::Vec3{0.0f, 0.0f, -100.0f}, 10.0f);
    CHECK(std::fabs(fraction - 0.05f) < 1e-5f);
}

// A sidecar sets or turns off the levels.
void sidecar_test() {
    const ModelSidecar set = ModelSidecar::parse(
        R"({"lod":{"screen":[0.4,0.2,0.1],"hysteresis":0.2}})");
    const std::vector<float> screen{0.4f, 0.2f, 0.1f};
    CHECK(set.lod.screen == screen);
    CHECK(std::fabs(set.lod.hysteresis - 0.2f) < 1e-6f);

    // No "lod": the defaults.
    const ModelSidecar none = ModelSidecar::parse("{}");
    const std::vector<float> defaults{0.25f, 0.08f};
    CHECK(none.lod.screen == defaults);

    // "off": no levels at all.
    CHECK_EQ(0, lod_of(R"("off")").pick(-1, 0.001f));

    // Only the hysteresis given: the default thresholds stay.
    CHECK(lod_of(R"({"hysteresis":0})").screen == defaults);
}

// A bad lod is refused.
void bad_lod_test() {
    CHECK(throws([] { lod_of(R"({"screen":[0.1,0.2]})"); }));
    CHECK(throws([] { lod_of(R"({"screen":[1.5]})"); }));
    CHECK(throws([] { lod_of(R"({"screen":[0]})"); }));
    CHECK(throws([] { lod_of(R"({"screen":[0.5,0.4,0.3,0.2]})"); }));
    CHECK(throws([] { lod_of(R"({"hysteresis":0.6})"); }));
    CHECK(throws([] { lod_of(R"({"distance":100})"); }));
    CHECK(throws([] { lod_of(R"("on")"); }));
}

// A robot sidecar holds only the lod.
void robot_sidecar_test() {
    const LodSettings settings = LodSettings::parse_file(
        R"({"lod":{"screen":[0.3]},"comment":"x"})");
    const std::vector<float> screen{0.3f};
    CHECK(settings.screen == screen);
    CHECK(throws([] { LodSettings::parse_file(R"({"fit":"box"})"); }));
}

// A level is named after its model.
void file_name_test() {
    CHECK_EQ(std::string("HUMMER.lod1"),
             LodSettings::file_name("HUMMER", 1));
    CHECK_EQ(std::string("SPIDBOT.robot.lod2"),
             LodSettings::file_name("SPIDBOT.robot", 2));
    CHECK_EQ(std::string("sprites/medkit.lod1"),
             LodSettings::file_name("sprites/medkit", 1));
}

/// A model of `nodes` (the first the root, the rest its children): a skin of
/// `skin`, a skinned triangle on skin joint `skin_joint` and a rigid one on
/// `rigid_node`.
std::shared_ptr<const retroeng::AnimatedModel> rig(
    const std::vector<std::string>& nodes, const std::vector<int>& skin,
    int skin_joint, int rigid_node) {
    retroeng::AnimatedModelBuilder builder;
    for (std::size_t i = 0; i < nodes.size(); ++i) {
        builder.add_node(nodes[i], i == 0 ? -1 : 0, retroeng::Trs{});
    }

    retroeng::GltfMaterial material;
    material.name = "m";
    builder.add_material(material);
    retroeng::AnimatedSkin skin_data;
    skin_data.joints = skin;
    skin_data.inverse_bind.assign(skin.size(), retroeng::Mat4::identity());
    builder.add_skin(skin_data);

    retroeng::AnimatedShape shape;
    shape.positions = {retroeng::Vec3::zero(), retroeng::Vec3::unit_x(),
                       retroeng::Vec3::unit_y()};
    shape.normals = std::vector<retroeng::Vec3>(3, retroeng::Vec3::unit_z());

    retroeng::AnimatedPart skinned;
    skinned.name = "skinned";
    skinned.material = 0;
    skinned.indices = {0, 1, 2};
    skinned.shapes = {shape};
    skinned.skin = 0;
    skinned.joints = std::vector<std::uint16_t>(12,
                                                static_cast<std::uint16_t>(
                                                    skin_joint));
    skinned.weights = std::vector<retroeng::Vec4>(
        3, retroeng::Vec4{1.0f, 0.0f, 0.0f, 0.0f});
    builder.add_part(skinned);

    retroeng::AnimatedPart rigid;
    rigid.name = "rigid";
    rigid.material = 0;
    rigid.indices = {0, 1, 2};
    rigid.shapes = {shape};
    rigid.node = rigid_node;
    builder.add_part(rigid);

    return std::make_shared<const retroeng::AnimatedModel>(builder.build());
}

// Animated levels ride the main joints by name.
void animated_levels_test() {
    const std::shared_ptr<const retroeng::AnimatedModel> main =
        rig({"root", "a", "b"}, {1, 2}, 0, 1);
    // The level lists its nodes in another order: its joint 0 is "b" (the main
    // skin's joint 1), its rigid part rides "b".
    const std::shared_ptr<const retroeng::AnimatedModel> level =
        rig({"root", "b", "a"}, {1, 2}, 0, 1);

    const AnimatedLods lods = AnimatedLods::merge(
        main, {level.get()}, LodSettings::defaults(), "test");

    CHECK(lods.merged());
    CHECK_EQ(2, lods.levels());
    const std::vector<int> level0{0, 1};
    const std::vector<int> level1{2, 3};
    CHECK(lods.parts(0) == level0);
    CHECK(lods.parts(1) == level1);
    CHECK_EQ(4, static_cast<int>(lods.model().parts().size()));
    CHECK_EQ(1, lods.model().parts()[2].joints->at(0));
    CHECK_EQ(2, lods.model().parts()[3].node);
    CHECK_EQ(static_cast<std::size_t>(3), lods.model().nodes().size());
}

// An animated level of another skeleton is not drawn.
void animated_level_of_another_skeleton_test() {
    const std::shared_ptr<const retroeng::AnimatedModel> main =
        rig({"root", "a", "b"}, {1, 2}, 0, 1);
    const std::shared_ptr<const retroeng::AnimatedModel> other =
        rig({"root", "x", "y"}, {1, 2}, 0, 1);

    const AnimatedLods lods = AnimatedLods::merge(
        main, {other.get()}, LodSettings::defaults(), "test");

    CHECK(!lods.merged());
    CHECK_EQ(1, lods.levels());
    CHECK(&lods.model() == main.get());
}

// A level draws with the main surfaces, matched by material name.
void material_map_test() {
    std::vector<retroeng::GltfMaterial> main(3);
    main[0].name = "metal";
    main[1].name = "glass";
    main[2].name = "paint";
    std::vector<retroeng::GltfMaterial> level(4);
    level[0].name = "glass";
    level[1].name = "metal";
    level[2].name = "other";

    // By name; else by index while the main model has one; else none.
    const std::vector<int> expected{1, 0, 2, -1};
    CHECK(ModelReplacement::material_map_of(level, main) == expected);
}

// The merged model keeps the main model's parts and its own materials.
void animated_levels_materials_test() {
    const std::shared_ptr<const retroeng::AnimatedModel> main =
        rig({"root", "a", "b"}, {1, 2}, 0, 1);
    const AnimatedLods none =
        AnimatedLods::merge(main, {}, LodSettings::defaults(), "test");
    CHECK(!none.merged());
    CHECK_EQ(1, none.levels());
    CHECK_EQ(2, static_cast<int>(none.parts(0).size()));
    CHECK(&none.model() == main.get());
}

}  // namespace

TEST_SUITE("lod") {

TEST_CASE("lod: first pick test") {
    first_pick_test();
}

TEST_CASE("lod: hysteresis test") {
    hysteresis_test();
}

TEST_CASE("lod: no view test") {
    no_view_test();
}

TEST_CASE("lod: fraction test") {
    fraction_test();
}

TEST_CASE("lod: sidecar test") {
    sidecar_test();
}

TEST_CASE("lod: bad lod test") {
    bad_lod_test();
}

TEST_CASE("lod: robot sidecar test") {
    robot_sidecar_test();
}

TEST_CASE("lod: file name test") {
    file_name_test();
}

TEST_CASE("lod: material map test") {
    material_map_test();
}

TEST_CASE("lod: animated levels test") {
    animated_levels_test();
}

TEST_CASE("lod: animated level of another skeleton test") {
    animated_level_of_another_skeleton_test();
}

TEST_CASE("lod: animated levels materials test") {
    animated_levels_materials_test();
}

}  // TEST_SUITE

}  // namespace skynet_tests
