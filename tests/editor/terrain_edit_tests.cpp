// TerrainEdit: whether it changed since it was loaded, and an autosave's
// terrain restored (the edited WLD back as one step that undoes and redoes; a
// file of another size or one that does not read refused).

#include "support/test_support.h"

#include <cstdint>
#include <memory>
#include <optional>
#include <stdexcept>
#include <vector>

#include "retroeng/editor/undo_stack.h"
#include "editor/terrain_edit.h"

namespace skynet_tests {
namespace {

using Bytes = std::vector<std::uint8_t>;
using skynet::editor::TerrainEdit;

constexpr int map = 300;
constexpr const char* label = "Restore autosave";

/// A terrain with a raised corner and a painted cell: the autosave's.
Bytes edited_wld() {
    std::unique_ptr<TerrainEdit> edited = TerrainEdit::create(map);
    std::vector<std::optional<double>> heights(
        static_cast<std::size_t>(edited->width() * edited->height()));
    heights[10] = 900.0;
    edited->set_heights(heights, "raise");
    edited->set_tile(3, 4, 17);
    return edited->to_bytes();
}

void brings_the_edits_back() {
    std::unique_ptr<TerrainEdit> terrain = TerrainEdit::create(map);
    const Bytes original = terrain->to_bytes();
    const Bytes autosave = edited_wld();
    REQUIRE(original != autosave);

    std::unique_ptr<retroeng::editor::UndoCommand> step =
        terrain->restore(autosave, label);
    REQUIRE(step != nullptr);
    CHECK(terrain->to_bytes() == autosave);
    CHECK(terrain->is_changed());
    CHECK_EQ(step->label(), label);

    step->undo();
    CHECK(terrain->to_bytes() == original);
    step->do_it();
    CHECK(terrain->to_bytes() == autosave);

    // Already as the autosave: nothing to restore.
    CHECK(terrain->restore(autosave, label) == nullptr);
}

void refuses_another_file() {
    std::unique_ptr<TerrainEdit> terrain = TerrainEdit::create(map);
    const Bytes original = terrain->to_bytes();
    const Bytes smaller = TerrainEdit::create(map, 128, 128)->to_bytes();
    CHECK_THROWS_AS(terrain->restore(smaller, label), std::runtime_error);
    CHECK_THROWS_AS(terrain->restore(Bytes{1, 2, 3}, label),
                    std::runtime_error);
    CHECK(terrain->to_bytes() == original);
}

// Save, the play-test's and the autosave's copies write a terrain only when
// is_changed(): it must say whether it differs from what was loaded.
void knows_when_it_changed() {
    std::unique_ptr<TerrainEdit> terrain = TerrainEdit::create(map);
    CHECK(!terrain->is_changed());
    terrain->set_tile(3, 4, 17);
    CHECK(terrain->is_changed());
    terrain->history().undo();
    CHECK(!terrain->is_changed());
}

}  // namespace

TEST_SUITE("terrain_edit") {

TEST_CASE("terrain_edit: an edit changes the terrain, its undo does not") {
    knows_when_it_changed();
}

TEST_CASE("terrain_edit: an autosave's terrain comes back as one step") {
    brings_the_edits_back();
}

TEST_CASE("terrain_edit: another size or a damaged file is refused") {
    refuses_another_file();
}

}  // TEST_SUITE

}  // namespace skynet_tests
