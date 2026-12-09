#pragma once

// Where the editor is (the open mission or arena, the shown instance, the
// camera), kept in the preferences for the next start.

#include <optional>

namespace skynet::editor {

class EditorCamera;
class EditorSession;
class PrefsFile;
class ShownLevel;
struct EditorOptions;
struct EditorPlace;

class PlaceKeeper {
public:
    PlaceKeeper(const EditorOptions& options, EditorSession& session,
                const ShownLevel& shown, const EditorCamera& camera,
                PrefsFile& prefs_file);

    /// The command line names the mission, instance or camera: the place kept
    /// is not restored.
    bool overridden() const;

    /// The place of the last run.
    const std::optional<EditorPlace>& kept() const;

    /// The place goes to the file from here on, or not (the command line chose
    /// it, or it is being restored).
    void keep() { kept_ = true; }
    void ignore() { kept_ = false; }
    /// The editor runs: the next level shown is the user's choice.
    void loop_started() { looping_ = true; }

    /// A level shown (not a rebuild where the camera is): once the editor runs
    /// it is the user's choice, kept.
    void level_shown();

    /// The place into the preferences, unless the command line chose it.
    void capture();

private:
    const EditorOptions& options_;
    EditorSession& session_;
    const ShownLevel& shown_;
    const EditorCamera& camera_;
    PrefsFile& prefs_file_;
    bool kept_ = false;
    bool looping_ = false;
};

}  // namespace skynet::editor
