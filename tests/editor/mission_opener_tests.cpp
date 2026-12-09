// The opener while the panels are built: the panels run inside the present,
// after the frame's draws were recorded with the shown level's meshes. An open
// asked there (a mission picked, the unsaved-edits question's Discard) waits
// for the next frame's start; one run then would free meshes the frame still
// draws ("mesh 95#6 is stale or none").

#include "support/test_support.h"

#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include "retroeng/core/file_io.h"
#include "editor/editor_camera.h"
#include "editor/editor_options.h"
#include "editor/editor_prefs.h"
#include "editor/editor_session.h"
#include "editor/editor_window.h"
#include "editor/mission_opener.h"
#include "editor/place_keeper.h"
#include "editor/prefs_file.h"
#include "editor/save_slot.h"
#include "editor/selection.h"
#include "editor/shown_level.h"
#include "editor/splash_screen.h"
#include "editor/view_choices.h"
#include "editor/window_reveal.h"
#include "formats/game_data.h"
#include "world/baking/block_store.h"

namespace skynet_tests {
namespace {

using skynet::editor::EditorCamera;
using skynet::editor::EditorOptions;
using skynet::editor::EditorPrefs;
using skynet::editor::EditorSession;
using skynet::editor::EditorWindow;
using skynet::editor::LevelChanges;
using skynet::editor::MissionOpener;
using skynet::editor::OpenTarget;
using skynet::editor::PlaceKeeper;
using skynet::editor::PrefsFile;
using skynet::editor::SaveSlot;
using skynet::editor::Selection;
using skynet::editor::ShownLevel;
using skynet::editor::SplashScreen;
using skynet::editor::ViewChoices;
using skynet::editor::WindowReveal;
using skynet::formats::GameData;
using skynet::formats::GameDataLocator;
using skynet::formats::GameKind;

/// Not in the mission table: the open starts (its splash step) and stops
/// there, no game data read.
constexpr int absent_mission = 999;

/// A SkyNET data folder holding only its probe file, removed at the end.
class ProbeData {
public:
    ProbeData() : dir_(unique_temp_dir("skynet-opener")) {
        retroeng::FileWriter probe(
            (dir_ / GameDataLocator::probe_sky_net).u8string());
        probe.close();
    }

    ~ProbeData() {
        std::error_code error;
        std::filesystem::remove_all(dir_, error);
    }

    ProbeData(const ProbeData&) = delete;
    ProbeData& operator=(const ProbeData&) = delete;

    std::string dir() const { return dir_.u8string(); }

private:
    std::filesystem::path dir_;
};

/// The opener without a window: its opens get as far as their splash step,
/// which `steps` records.
struct OpenerRig {
    ProbeData folder;
    std::unique_ptr<GameData> data = GameData::open(folder.dir());
    EditorSession session{*data, nullptr};
    EditorOptions options;
    EditorPrefs prefs;
    ViewChoices view;
    EditorWindow window;
    std::vector<std::string> steps;
    WindowReveal reveal{
        options, window,
        std::make_unique<SplashScreen>(
            [this](const std::string& status) { steps.push_back(status); })};
    ShownLevel shown{session, window, prefs, view, reveal};
    EditorCamera camera{prefs};
    Selection selection{session, shown};
    PrefsFile prefs_file{prefs, std::nullopt};
    SaveSlot save_slot{folder.dir(), {}};
    PlaceKeeper place{options, session, shown, camera, prefs_file};
    MissionOpener opener{session,    shown,     camera, selection, prefs_file,
                         save_slot,  window,    reveal, place};
};

// Asked while the panels are built, the open waits for the next frame's start.
void open_from_panels_waits() {
    OpenerRig rig;
    REQUIRE(rig.data != nullptr);
    const std::string opening =
        SplashScreen::mission(absent_mission, GameKind::SkyNet);

    rig.opener.set_changes(LevelChanges::NextFrame);
    rig.opener.open_target(OpenTarget{GameKind::SkyNet, absent_mission, false});
    rig.opener.set_changes(LevelChanges::Now);
    CHECK(rig.steps.empty());

    rig.opener.show_asked();
    REQUIRE_EQ(std::size_t{1}, rig.steps.size());
    CHECK_EQ(opening, rig.steps.front());

    rig.opener.show_asked();
    CHECK_EQ(std::size_t{1}, rig.steps.size());
}

// Outside the panels (the MCP calls, the batch runs) the open runs at once.
void open_outside_panels_runs() {
    OpenerRig rig;
    REQUIRE(rig.data != nullptr);

    rig.opener.open_target(OpenTarget{GameKind::SkyNet, absent_mission, false});
    CHECK_EQ(std::size_t{1}, rig.steps.size());
}

}  // namespace

TEST_SUITE("mission_opener") {

TEST_CASE("mission_opener: an open from the panels waits") {
    open_from_panels_waits();
}

TEST_CASE("mission_opener: an open outside the panels runs") {
    open_outside_panels_runs();
}

}  // TEST_SUITE

}  // namespace skynet_tests
