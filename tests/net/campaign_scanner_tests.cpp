// Port of SkyNet.Game.Tests/Campaign/CampaignScannerTests.cs: the motion
// detector (weapon record 13) in the campaign, owned from the start, key 1
// toggles it with the pipe, and in hand it plots the robots DOS's actor sweep
// lists (FUN_0011ff00's single-player branch). Data tests run when
// SKYNET_TEST_DATA names SkyNET's folder.

#include "support/test_support.h"

#include <cmath>
#include <cstdlib>
#include <memory>
#include <vector>

#include "formats/game_data.h"
#include "gameplay/campaign/game_session.h"
#include "gameplay/campaign/save_game.h"
#include "gameplay/enemies/robots.h"
#include "net/motion_detector.h"
#include "ui/hud/scanner_view.h"
#include "gameplay/weapons/inventory.h"
#include "render/weapons/view_model.h"
#include "gameplay/weapons/weapon_data.h"

namespace skynet_tests {

namespace {

using retroeng::Vec3;
using retroeng::render::RectF;
using skynet::formats::GameData;
using skynet::formats::GameKind;
using skynet::campaign::GameSession;
using skynet::campaign::SaveFile;
using skynet::campaign::SaveGame;
using skynet::net::MotionDetector;
using skynet::net::ScannerBlip;
using skynet::weapons::Scanner;
using skynet::net::ScannerPoint;
using skynet::hud::ScannerView;
using skynet::Damage;
using skynet::DamageKind;
using skynet::weapons::Inventory;
using skynet::weapons::ViewModelLayout;
using skynet::weapons::WeaponTable;

constexpr float pi = 3.14159265358979f;

bool has_blip(const std::vector<ScannerBlip>& blips, const ScannerPoint& at) {
    for (const ScannerBlip& b : blips) {
        if (b.at == at) {
            return true;
        }
    }
    return false;
}

void skynet_soldier_starts_with_the_scanner_on_key_1() {
    Inventory inv(WeaponTable::for_game(GameKind::SkyNet));
    CHECK(inv.owns(WeaponTable::motion_detector));

    // Key 1's group is [0, 13]: the pipe, then the scanner, then the pipe.
    CHECK(inv.select_group(0));
    CHECK_EQ(WeaponTable::pipe, inv.primary());
    inv.tick(Inventory::switch_lock);
    CHECK(inv.select_group(0));
    CHECK_EQ(WeaponTable::motion_detector, inv.primary());
    inv.tick(Inventory::switch_lock);
    CHECK(inv.select_group(0));
    CHECK_EQ(WeaponTable::pipe, inv.primary());
}

void future_shock_soldier_has_no_scanner() {
    Inventory inv(WeaponTable::for_game(GameKind::FutureShock));
    CHECK(!inv.owns(WeaponTable::motion_detector));
}

void plot_rotates_the_robots_and_names_nobody() {
    // Facing -X (yaw pi/2): ahead is -X, right is -Z.
    const Vec3 eye{};
    const float yaw = pi / 2.0f;
    const Vec3 ahead{-1280.0f, 0.0f, 0.0f};  // 1152 u ahead: 9 pixels up
    const Vec3 right{0.0f, 0.0f, -640.0f};   // 640 u right: 5 pixels right
    const Vec3 behind{500.0f, 0.0f, 0.0f};   // under the holder: off screen
    const Vec3 far{0.0f, 0.0f, -3000.0f};    // 23 pixels right: off screen

    const auto plot = Scanner::scan(
        std::vector<Vec3>{ahead, right, behind, far}, eye, yaw);
    CHECK(plot.blips.size() == 2);
    if (plot.blips.size() == 2) {
        CHECK(plot.blips[0].at == (ScannerPoint{39, 23}));
        CHECK(plot.blips[1].at == (ScannerPoint{39 + 5, 32}));
        CHECK((!plot.blips[0].target && !plot.blips[1].target));
    }
    CHECK(!plot.target);
}

void in_hand_the_scanner_plots_the_robots(GameData& data) {
    GameSession session(data);
    session.start_mission(*session.table().by_number(1));
    auto& inv = session.weapons().inventory();
    CHECK(inv.owns(WeaponTable::motion_detector));
    CHECK(!session.detector_active());
    CHECK(inv.select(WeaponTable::motion_detector));
    CHECK(session.detector_active());

    // 640 u south of a robot, facing it (yaw 0 looks down -Z): a blip
    // (-576 + 64) >> 7 = 4 pixels up.
    skynet::enemies::Enemy* robot = nullptr;
    for (const auto& r : session.robots()->all()) {
        if (r->alive() && !r->on_path()) {
            robot = r.get();
            break;
        }
    }
    CHECK(robot != nullptr);
    if (robot == nullptr) {
        return;
    }
    session.player().spawn(robot->position() + Vec3{0.0f, 0.0f, 640.0f}, 0.0f);
    const ScannerPoint spot{Scanner::holder.x,
                            Scanner::holder.y - 4};
    CHECK(has_blip(session.scanner().blips, spot));
    CHECK(!session.scanner().target);

    // Dead (0x2c bit 4), it is off the list.
    robot->take_damage(
        Damage{1e6f, DamageKind::Direct, robot->position(), true});
    CHECK(!robot->alive());
    CHECK(!has_blip(session.scanner().blips, spot));

    // The pipe in hand: no plot (a switch waits out the last one's lock).
    inv.tick(Inventory::switch_lock);
    CHECK(inv.select(WeaponTable::pipe));
    CHECK(!session.detector_active());
}

void a_saved_game_keeps_the_scanner_in_hand(GameData& data) {
    GameSession a(data);
    a.start_mission(*a.table().by_number(1));
    CHECK(a.weapons().inventory().select(WeaponTable::motion_detector));
    const SaveGame save = SaveFile::read(
        SaveFile::write(a.capture(skynet::campaign::unix_epoch_ticks)));

    GameSession b(data);
    b.load(save);
    CHECK(b.weapons().inventory().owns(WeaponTable::motion_detector));
    CHECK_EQ(WeaponTable::motion_detector, b.weapons().inventory().primary());
    CHECK(b.detector_active());
}

void view_puts_a_blip_one_art_pixel_wide() {
    // 1280 x 960: an art pixel is ViewModelLayout::scale screen pixels.
    const float s = ViewModelLayout::scale(1280, 960);
    const RectF gun{100.0f, 200.0f, 72.0f * s, 82.0f * s};
    const RectF rect =
        ScannerView::blip(ScannerBlip{ScannerPoint{39, 23}, false}, gun, s);
    CHECK(std::fabs(rect.x - (100.0f + 39.0f * s)) < 1e-4f);
    CHECK(std::fabs(rect.y - (200.0f + 23.0f * s)) < 1e-4f);
    CHECK((rect.width == s && rect.height == s));
}

}  // namespace

TEST_SUITE("campaign_scanner") {

TEST_CASE("campaign_scanner: skynet soldier starts with the scanner on key 1") {
    skynet_soldier_starts_with_the_scanner_on_key_1();
}

TEST_CASE("campaign_scanner: future shock soldier has no scanner") {
    future_shock_soldier_has_no_scanner();
}

TEST_CASE("campaign_scanner: plot rotates the robots and names nobody") {
    plot_rotates_the_robots_and_names_nobody();
}

TEST_CASE("campaign_scanner: view puts a blip one art pixel wide") {
    view_puts_a_blip_one_art_pixel_wide();
}

TEST_CASE("campaign_scanner: game data") {

    const char* dir = std::getenv("SKYNET_TEST_DATA");
    if (dir == nullptr) {
        return;
    }
    const std::unique_ptr<GameData> data = GameData::open(dir);
    if (!data) {
        return;
    }
    in_hand_the_scanner_plots_the_robots(*data);
    a_saved_game_keeps_the_scanner_in_hand(*data);
}

}  // TEST_SUITE

}  // namespace skynet_tests
