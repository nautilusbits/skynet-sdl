// Port of SkyNet.Edit.Tests/EditorWindowsTests.cs
// (Closing_a_panel_clears_its_view_menu_tick): a docked panel's X clears its
// View-menu tick and no other.

#include "support/test_support.h"

#include <array>
#include <string>

#include "editor/editor_layout.h"
#include "editor/editor_panels.h"
#include "editor/editor_prefs.h"

namespace skynet_tests {
namespace {

using skynet::editor::EditorLayout;
using skynet::editor::EditorPanel;
using skynet::editor::EditorPanels;
using skynet::editor::EditorPrefs;

constexpr std::array<EditorPanel, 6> all_panels{
    EditorPanel::Outliner, EditorPanel::Details,    EditorPanel::Place,
    EditorPanel::Mission,  EditorPanel::Validation, EditorPanel::Log};

void closing_clears_its_tick() {
    for (const EditorPanel panel : all_panels) {
        EditorPrefs prefs;
        for (bool* tick : {&prefs.show_outliner, &prefs.show_properties,
                           &prefs.show_place, &prefs.show_mission,
                           &prefs.show_validation, &prefs.show_log}) {
            *tick = true;
        }

        CHECK(EditorPanels::shown(prefs, panel));
        EditorPanels::hide(prefs, panel);
        CHECK(!EditorPanels::shown(prefs, panel));
        int still = 0;
        for (const EditorPanel other : all_panels) {
            still += EditorPanels::shown(prefs, other) ? 1 : 0;
        }
        CHECK_EQ(static_cast<int>(all_panels.size()) - 1, still);
    }
}

// An old layout's Triggers window (now Details' Trigger section) is dropped;
// every other section stays as it was.
void layout_drops_triggers() {
    const std::string old =
        "[Window][Outliner]\nPos=0,20\nDockId=0x00000003,0\n\n"
        "[Window][Triggers]\nPos=0,300\nDockId=0x00000004,0\n\n"
        "[Docking][Data]\nDockSpace ID=0x1 Pos=0,20\n";
    const std::string migrated = EditorLayout::migrate(old);
    CHECK(migrated.find("Triggers") == std::string::npos);
    CHECK(migrated.find("[Window][Outliner]\nPos=0,20") !=
          std::string::npos);
    CHECK(migrated.find("[Docking][Data]\nDockSpace ID=0x1") !=
          std::string::npos);
    CHECK_EQ(migrated, EditorLayout::migrate(migrated));
}

}  // namespace

TEST_SUITE("edit_panels") {

TEST_CASE("edit_panels: closing clears its tick") {
    closing_clears_its_tick();
}

TEST_CASE("edit_panels: an old layout drops the Triggers window") {
    layout_drops_triggers();
}

}  // TEST_SUITE

}  // namespace skynet_tests
