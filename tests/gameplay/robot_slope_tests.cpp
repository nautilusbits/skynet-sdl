// IMPROVED robots on a hillside fight the soldier below them (owner report,
// 2.0.6: Future Shock MAP.050, a robot on the slope above him never reacted).
// Needs SKYNET_TEST_DATA (the AIS scripts and models).

#include "support/test_support.h"

#include <cstdlib>
#include <memory>
#include <vector>

#include "gameplay/robot_fight.h"

namespace skynet_tests {

namespace {

using retroeng::Vec3;
using skynet::enemies::Enemy;
using skynet::enemies::RobotAi;
using skynet::enemies::RobotAlert;
using namespace fight;

constexpr float pi = 3.14159265358979323846f;

std::unique_ptr<skynet::formats::GameData> real_data() {
    const char* dir = std::getenv("SKYNET_TEST_DATA");
    if (dir == nullptr || *dir == '\0') {
        return nullptr;
    }
    return skynet::formats::GameData::open(dir);
}

/// A hillside rising to -Z by `grade` (rise per unit), flat at Y 0 for Z > 0.
std::vector<retroeng::physics::Triangle> hill(float grade) {
    constexpr float l = 20000.0f;
    const float top = l * grade;
    return {{{-l, 0.0f, 0.0f}, {-l, 0.0f, l}, {l, 0.0f, l}, -1},
            {{-l, 0.0f, 0.0f}, {l, 0.0f, l}, {l, 0.0f, 0.0f}, -1},
            {{-l, top, -l}, {-l, 0.0f, 0.0f}, {l, 0.0f, 0.0f}, -1},
            {{-l, top, -l}, {l, 0.0f, 0.0f}, {l, top, -l}, -1}};
}

/// What the robot did in the fight.
struct Duel {
    bool combat = false;
    int shots = 0;
};

/// A robot `up` units up a 45 degree hill, facing down at him on the flat
/// 400 past its foot (900 flat, 500 below).
Duel duel(const skynet::formats::GameData& data, int type, float seconds) {
    constexpr float grade = 1.0f;
    constexpr float up = 500.0f;
    const Vec3 feet{0.0f, 0.0f, 400.0f};
    Rig rig(data, hill(grade), RobotAi::Improved, feet);
    Enemy& robot =
        rig.robots->add(type, Vec3{0.0f, up * grade + 50.0f, -up}, pi);

    Duel d;
    const int ticks = static_cast<int>(seconds / dt);
    for (int t = 0; t < ticks; ++t) {
        rig.step();
        d.combat = d.combat || robot.alertness() == RobotAlert::Combat;
    }
    d.shots = robot.shots_fired();
    return d;
}

}  // namespace

TEST_SUITE("robot_slope") {

// The script's range must be the gun's: a T-800 that read the flat distance
// stood in range on the slope, 3D out of its gun's 800, and never fired.
TEST_CASE("robot_slope: fires down the hill") {
    const std::unique_ptr<skynet::formats::GameData> data = real_data();
    if (data == nullptr) {
        return;
    }

    for (int type : {t800_type, raptor_type}) {
        CAPTURE(type);
        const Duel d = duel(*data, type, 10.0f);
        CHECK(d.combat);
        CHECK(d.shots > 0);
    }
}

}  // TEST_SUITE

}  // namespace skynet_tests
