// The editor's unsaved robot-model edits as the save mod's overlay
// (RobotModelEdits::overlay + ModContent::mount): a staged file is read at
// the save mod's rank, a reverted one falls through to a lower mod, and an
// overlay of a mod not mounted leaves the edits out, not the mods.

#include "support/test_support.h"

#include <atomic>
#include <filesystem>
#include <fstream>
#include <optional>
#include <random>
#include <string>
#include <system_error>
#include <vector>

#include "retroeng/core/gltf.h"
#include "retroeng/core/virtual_file_system.h"
#include "retroeng/editor/undo_stack.h"
#include "assets/mods/mod_content.h"
#include "editor/robot_model_edits.h"

namespace skynet_tests {
namespace {

namespace fs = std::filesystem;
using Bytes = std::vector<std::uint8_t>;
using skynet::editor::RobotModelEdits;
using skynet::editor::RobotModelState;
using skynet::mods::ModContent;

constexpr const char* robot = "T800PST.3D";
constexpr const char* robot_path = "models/T800PST.robot.glb";

/// A throw-away folder, removed when the test ends.
class Folder {
public:
    Folder() {
        static std::atomic<int> counter{0};
        path_ = fs::temp_directory_path() /
                ("skynet-robot-overlay-" +
                 std::to_string(std::random_device{}() & 0x7fffffff) + "-" +
                 std::to_string(counter.fetch_add(1)));
        fs::create_directories(path_);
    }
    ~Folder() {
        std::error_code error;
        fs::remove_all(path_, error);
    }
    Folder(const Folder&) = delete;
    Folder& operator=(const Folder&) = delete;

    const fs::path& path() const { return path_; }

private:
    fs::path path_;
};

Bytes text(const std::string& value) { return Bytes(value.begin(), value.end()); }

void write(const fs::path& path, const Bytes& bytes) {
    fs::create_directories(path.parent_path());
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out.write(reinterpret_cast<const char*>(bytes.data()),
              static_cast<std::streamsize>(bytes.size()));
}

/// One triangle as a .glb the editor takes as a whole robot.
Bytes triangle_glb() {
    retroeng::GltfPrimitive primitive;
    primitive.positions = {{-0.5f, 0.0f, -0.5f},
                           {0.5f, 0.0f, 0.5f},
                           {0.5f, 2.0f, 0.5f}};
    primitive.indices = {0, 1, 2};
    primitive.material = -1;
    return retroeng::Gltf::write_glb({primitive}, {}, {});
}

/// The robot's file as the mounted mods read it (none: no mod has one).
std::optional<Bytes> mounted_robot() {
    const auto files = ModContent::files();
    return files ? files->try_read_all_bytes(robot_path) : std::nullopt;
}

// Mods "low" and "save" both have the robot; the editor writes into "save".
void edits_sit_at_the_save_mods_rank() {
    Folder root;
    write(root.path() / "low" / robot_path, text("low"));
    write(root.path() / "save" / robot_path, text("disk"));
    const std::string mods = root.path().u8string();

    RobotModelEdits edits;
    edits.mod_folder = (root.path() / "save").u8string();
    retroeng::editor::UndoStack history;

    // Reverted: the save mod's file hidden, the lower mod's shows.
    edits.revert(history, robot);
    CHECK(edits.state_of(robot) == RobotModelState::Reverted);
    ModContent::mount(mods, {"low", "save"}, true, {edits.overlay("save")});
    CHECK(mounted_robot() == text("low"));
    CHECK_EQ(std::size_t{2}, ModContent::enabled().size());

    // A mod above the save mod still wins over its edits.
    ModContent::mount(mods, {"save", "low"}, true, {edits.overlay("save")});
    CHECK(mounted_robot() == text("low"));

    // Replaced: the staged bytes, before anything is saved.
    const fs::path picked = root.path() / "picked.glb";
    write(picked, triangle_glb());
    edits.replace(history, robot, picked);
    CHECK(edits.state_of(robot) == RobotModelState::Unsaved);
    ModContent::mount(mods, {"low", "save"}, true, {edits.overlay("save")});
    CHECK(mounted_robot() == triangle_glb());

    // Undone twice: nothing pending, the disk as it is.
    history.undo();
    history.undo();
    CHECK(!edits.dirty());
    ModContent::mount(mods, {"low", "save"}, true, {edits.overlay("save")});
    CHECK(mounted_robot() == text("disk"));
    ModContent::unmount();
}

// A save mod not in the stack (not written yet): the mods mount, the edits
// are left out.
void an_overlay_of_a_missing_mod_is_left_out() {
    Folder root;
    write(root.path() / "low" / robot_path, text("low"));

    retroeng::ModOverlay gone{"gone", {}};
    gone.files.emplace(robot_path, text("edit"));
    ModContent::mount(root.path().u8string(), {"low"}, true, {gone});
    CHECK(mounted_robot() == text("low"));
    CHECK_EQ(std::size_t{1}, ModContent::enabled().size());
    ModContent::unmount();
}

}  // namespace

TEST_SUITE("robot_overlay") {

TEST_CASE("robot_overlay: edits sit at the save mods rank") {
    edits_sit_at_the_save_mods_rank();
}

TEST_CASE("robot_overlay: an overlay of a missing mod is left out") {
    an_overlay_of_a_missing_mod_is_left_out();
}

}  // TEST_SUITE

}  // namespace skynet_tests
