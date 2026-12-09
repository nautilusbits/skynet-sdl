#pragma once

// File > Open Mission and Open Arena: the missions and deathmatch arenas there
// are and their labels.

#include <map>
#include <string>

#include "formats/game_data.h"

namespace skynet::formats {
class GameData;
}

namespace skynet::editor {

class EditorSession;
class UnsavedPrompt;

class MissionBrowser {
public:
    MissionBrowser(EditorSession& session, UnsavedPrompt& prompt);

    void draw_missions();
    /// File > Open Arena: the deathmatch arenas the host menu offers
    /// (NETLEVEL.PRS), SkyNET's data.
    void draw_arenas();
    /// A mission's label in the Open dialog: "number  MAP.map  title".
    std::string mission_label(formats::GameKind game, int number);

    void open_missions() { show_open_ = true; }
    void open_arenas() { show_arenas_ = true; }
    /// The labels are read again (a new mission was made).
    void forget_names() { mission_names_.clear(); }

private:
    /// Its missions' labels, from MDMDBRIF.BSA (or the mods' briefings).
    static std::map<int, std::string> mission_names(formats::GameData& data);

    EditorSession& session_;
    UnsavedPrompt& prompt_;
    /// The File menu's dialogs: Open Mission, Save As Mod, and the close with
    /// unsaved edits.
    bool show_open_ = false;
    bool show_arenas_ = false;
    /// The missions' labels, read once per data set.
    std::map<formats::GameKind, std::map<int, std::string>> mission_names_;
};

}  // namespace skynet::editor
