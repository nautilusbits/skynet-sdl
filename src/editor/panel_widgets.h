#pragma once

// Small ImGui widgets several panels share.

namespace skynet::editor {

class PrefsFile;

/// A whole number typed and taken on Enter (ImGui's InputInt has no
/// Enter-only mode); true with the new value when one was entered.
bool int_field(const char* label, int& value);

/// The view distance (View menu, Preferences): world units; the far left end
/// is the map's own.
void view_distance_slider(PrefsFile& prefs_file);

}  // namespace skynet::editor
