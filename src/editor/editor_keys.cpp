// Port of SkyNet.Edit/EditorKeys.cs: the keys F1 and --help list.

#include "editor/editor_keys.h"

#include <cstring>
#include <string>
#include <vector>

namespace skynet::editor::editor_keys {
namespace {

constexpr std::size_t key_column = 26;

// The rows of EditorKeys.cs in its order (an empty both is a blank line).
constexpr Row key_rows[] = {
    {"Ctrl+O", "open a mission"},
    {"Ctrl+S", "save to your mod (File > Choose Mod to Save To... picks it)"},
    {"Ctrl+Z", "undo"},
    {"Ctrl+Y / Ctrl+Shift+Z", "redo"},
    {"F1", "help on the item or panel under the pointer, else these keys"},
    {"F11", "fullscreen"},
    {"F5 / Shift+F5", "preview the shown level (Shift: from the camera)"},
    {"Ctrl+F5 / Ctrl+Shift+F5",
     "play-test in the game window (Shift: from the camera)"},
    {"` (in a preview)",
     "the game's console: cheats, difficulty, robotai (Esc closes)"},
    {"F6", "fire the selected trigger"},
    {"Space",
     "play / pause the focused viewer (sound, music, sprite, model, robot, "
     "effect)"},
    {"", ""},
    {"", "Viewport (hovered or focused, no text field edited):"},
    {"Right mouse", "held: look"},
    {"W / A / S / D", "right mouse held: fly forward / left / back / right"},
    {"Q / E", "right mouse held: fly down / up"},
    {"Shift", "right mouse held: fly faster"},
    {"Left click", "select the object under the pointer"},
    {"Ctrl+click", "add to the selection or take out (Terrain mode: pick)"},
    {"W / E", "move / rotate gizmo"},
    {"L", "gizmo local / world axes"},
    {"Left drag", "a handle: move or turn the selection (one undo step)"},
    {"Alt+drag", "duplicate the selection and drag the copies"},
    {"Drag (from empty space)", "box select: select what the rectangle holds"},
    {"Shift+drag / Ctrl+drag", "box select: add to / take from the selection"},
    {"End", "drop the selection to the floor"},
    {"Del", "delete the selection"},
    {"Ctrl+D", "duplicate the selection"},
    {"Ctrl+C / Ctrl+X", "copy / cut the selection"},
    {"Ctrl+V / Ctrl+Shift+V", "paste at the pointer / in place"},
    {"Esc",
     "stop placing, link picking (Details' Pick in view, graph Pick) or an "
     "asset drag"},
    {"Home", "camera back to the player start"},
    {"Shift+2 / Shift+1", "Terrain mode on / off (back to selecting)"},
    {"", ""},
    {"", "Terrain mode:"},
    {"Left drag", "paint the tool (one undo step a stroke)"},
    {"Shift+drag", "invert: Raise lowers, Lower raises"},
    {"Ctrl+click", "pick: Flatten's height, Paint's tile"},
    {"[ / ]", "brush radius smaller / larger"},
    {"", ""},
    {"", "Trigger graph (focused):"},
    {"Left drag", "move nodes; on empty canvas a box selects (Shift adds)"},
    {"Shift+click / Ctrl+click", "add a node / toggle it"},
    {"Alt+click", "on a link: cut it"},
    {"Del", "delete the selection"},
    {"F", "frame the selection"},
    {"Home", "fit all"},
    {"Right drag / Middle drag", "pan (right click: add a node)"},
    {"Wheel", "zoom"},
    {"Left click after Pick",
     "an object field (next): the object clicked in the view sets it (Esc "
     "cancels)"},
    {"Outliner row drag", "dropped on an object field: sets it"},
    {"", ""},
    {"", "Outliner: double-click a row flies there. Model and effect viewers: "
         "drag turns, wheel zooms, double-click resets."},
};

}  // namespace

const Row* rows() { return key_rows; }

std::size_t row_count() { return sizeof key_rows / sizeof key_rows[0]; }

std::string text() {
    std::string result;
    bool first = true;
    for (const Row& row : key_rows) {
        if (!first) {
            result.push_back('\n');
        }
        first = false;
        if (std::strlen(row.keys) == 0) {
            result += row.what;
            continue;
        }
        result += "  ";
        result += row.keys;
        const std::size_t length = std::strlen(row.keys);
        for (std::size_t i = length; i < key_column; ++i) {
            result.push_back(' ');
        }
        result += row.what;
    }
    return result;
}

}  // namespace skynet::editor::editor_keys
