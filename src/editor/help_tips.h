#pragma once

// The help texts in the panels: an item's tooltip, and what F1 opens.
//
//   ImGui::Checkbox(...);
//   help_tips::item(HelpPanel::Toolbar, "Grid");   tooltip on hover; F1 there
//                                                  opens the item's help
//   help_tips::window(HelpPanel::Details);         F1 over the panel elsewhere
//                                                  opens the panel's help
//
// F1 is read at the frame's start, before the panels: it takes what the last
// frame's pointer was over.

#include <optional>
#include <string>

#include "editor/help_texts.h"

namespace skynet::editor {

/// What F1 shows help for: an item of a panel, or (item null) the panel.
struct HelpSubject {
    HelpPanel panel = HelpPanel::Menus;
    const ItemHelp* item = nullptr;
};

namespace help_tips {

/// The last item drawn: its tooltip when hovered, and F1's subject. Nothing
/// when `id` has no help.
void item(HelpPanel panel, const std::string& id);

/// Item `id`'s help, found as `section/id` first, then as `id` (Details' rows
/// share labels across sections: "Robot/on death", "on death").
const ItemHelp* find(HelpPanel panel, const std::string& section,
                     const std::string& id);

/// As item(), with the help found already (null: nothing).
void item(HelpPanel panel, const ItemHelp* help);

/// The current window is `panel`'s: F1 over it (not over an item with help),
/// or with the pointer outside every panel while it has the keyboard, opens
/// the panel's help.
void window(HelpPanel panel);

/// F1's subject: what the pointer was over in the last frame, else the panel
/// with the keyboard.
std::optional<HelpSubject> hovered();

}  // namespace help_tips

}  // namespace skynet::editor
