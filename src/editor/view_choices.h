#pragma once

// What the View menu chooses for the 3D view: the look with its ENHANCED
// OPTIONS, and the entity kinds drawn.

#include "core/look.h"
#include "editor/surfaces.h"
#include "settings/menu_settings.h"

namespace skynet::editor {

class EditorPrefs;
struct EditorOptions;

struct ViewChoices {
    settings::MenuSettings settings;
    /// FLAT over ORIGINAL (View > Look); not kept in the preferences.
    Surfaces surfaces = Surfaces::Textured;

    /// The View menu's entity kinds.
    bool links = true;
    bool markers = true;
    bool lights = true;
    bool sprites = true;
    bool robots = true;
    bool effects = true;

    /// The look the command line names, else the file's; ENHANCED OPTIONS from
    /// the file.
    void start(const EditorOptions& options, const EditorPrefs& prefs);

    /// The entity kinds from the preferences (start, reset, the pref command).
    void kinds_from(const EditorPrefs& prefs);

    /// The look and ENHANCED OPTIONS from the preferences (reset, the pref
    /// command).
    void look_from(const EditorPrefs& prefs);

    /// The look's name: ORIGINAL, ENHANCED or FLAT.
    const char* look_name() const;

    /// The kinds and the look into the preferences; true when one changed.
    bool keep(EditorPrefs& prefs);

private:
    /// The look the file holds for this run (the command line's when it set
    /// it): only a change from it is written.
    Look look_kept_ = Look::Original;
};

}  // namespace skynet::editor
