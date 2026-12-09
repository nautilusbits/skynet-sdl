#pragma once

// The editor's help texts, one table per panel: an item's label, its tooltip
// (what it changes and what it is for) and, where the DOS meaning is known,
// its technical note (record field, act code, value range). The tooltips and
// F1 both read them.
//
//   help_texts::find(HelpPanel::Terrain, "Turn")
//     -> {"Turn", "Rotate tiles", "Turns the ground pictures...", ""}

#include <cstddef>
#include <string_view>

namespace skynet::editor {

/// The panels and menus with a help table.
enum class HelpPanel {
    Menus,
    Toolbar,
    Preferences,
    Outliner,
    Details,
    RobotType,
    Triggers,
    Place,
    Mission,
    Validation,
    Graph,
    Tables,
    Effects,
    Assets,
    Terrain,
    NewMap,
    Count,
};

/// One item: `id` names it in the code (the widget's ID, a Details row's
/// label); `label` is what the panel shows; `tech` may be empty.
struct ItemHelp {
    const char* id;
    const char* label;
    const char* tip;
    const char* tech;
};

/// One panel: its title, what it is for, and its items.
struct PanelHelp {
    const char* title;
    const char* about;
    const ItemHelp* items;
    std::size_t count;
};

namespace help_texts {

const PanelHelp& panel(HelpPanel panel);

/// The help of item `id` of `panel`; null when it has none.
const ItemHelp* find(HelpPanel panel, std::string_view id);

/// The label `id` shows in `panel`: its help's, else `id` itself.
const char* label(HelpPanel panel, const char* id);

}  // namespace help_texts

}  // namespace skynet::editor
