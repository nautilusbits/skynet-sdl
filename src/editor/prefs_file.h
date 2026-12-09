#pragma once

// The editor's preferences and the file they are kept in: a change marks them,
// they are written a moment after the last one.

#include <cstdint>
#include <optional>
#include <string>

#include "editor/editor_prefs.h"

namespace skynet::editor {

class PrefsFile {
public:
    /// `path`: null when this run writes no preferences.
    PrefsFile(EditorPrefs prefs, std::optional<std::string> path);

    EditorPrefs& prefs() { return prefs_; }
    const std::optional<std::string>& path() const { return path_; }

    /// A preference changed.
    void mark() { changed_ = true; }

    void save();

    /// Writes the preferences a moment after the last change (not while a
    /// widget is held).
    void save_when_due();

private:
    EditorPrefs prefs_;
    std::optional<std::string> path_;
    bool changed_ = false;
    std::int64_t due_ = 0;
};

}  // namespace skynet::editor
