#pragma once

// Autosave (Preferences > Autosave): every N minutes while the document has
// unsaved edits, a copy of them (layers, mission, terrains) into the cache's
// autosave folder (AutosaveStore), never into the save mod. A document opened
// with a copy newer than its mod asks whether to restore it; nothing is
// restored without that answer.
//
//   frame()   dirty for N minutes since the last copy -> AutosaveStore::write
//   opened()  AutosaveStore::newer -> the question; Restore -> one undo step

#include <chrono>
#include <optional>
#include <string>

#include "editor/autosave_store.h"

namespace skynet::editor {

class EditorPrefs;
class EditorSession;
class LevelTerrain;
class SaveSlot;
struct EditorOptions;

/// How the document's edits ended: written to the mod, or dropped.
enum class AutosaveEnd { Saved, Discarded };

class Autosave {
public:
    static constexpr const char* folder_name = "autosave";

    Autosave(EditorSession& session, SaveSlot& save_slot,
             LevelTerrain& terrain, const EditorPrefs& prefs);

    /// The run's autosave folder: <cache>/autosave; a run with its own
    /// --prefs keeps it in cache/autosave beside that file; none (off) for an
    /// offscreen run without one, which never touches the user's files.
    static std::optional<std::string> root_of(
        const EditorOptions& options,
        const std::optional<std::string>& prefs_path);

    /// The folder this run autosaves to (none: off); before the first frame.
    void start(const std::optional<std::string>& root);

    /// A copy written when the document has been unsaved for the interval.
    void frame();
    /// A document stands: a newer copy of it is offered.
    void opened();
    /// The restore question and File > Restore Autosave's list.
    void draw();
    /// File > Restore Autosave: the open mission's kept copies listed.
    void open_list() { list_open_ = true; }
    /// The edits saved or discarded: this run's copies go (an earlier run's
    /// only after its restore was saved, or by Delete autosaves).
    void discard(AutosaveEnd end);

private:
    using Clock = std::chrono::steady_clock;

    /// The open document's name in the store.
    std::string doc() const;
    void write();
    /// The copy in `folder` brought back as one undo step.
    void restore(const std::string& folder);
    /// The question's words: when the copy is from and what it brings back.
    std::string offer_text(const std::string& folder);
    void draw_offer();
    void draw_list();

    EditorSession& session_;
    SaveSlot& save_slot_;
    LevelTerrain& terrain_;
    const EditorPrefs& prefs_;
    std::optional<AutosaveStore> store_;
    /// This run's start: copies stamped after it are its own.
    std::string run_stamp_;
    /// When the interval runs from: the first unsaved edit, or the last copy.
    std::optional<Clock::time_point> since_;
    /// The document name the last copy went under (a Save As renames it).
    std::string written_doc_;
    /// The copy offered back, and the document's name when it opened.
    std::optional<std::string> offer_;
    std::string offer_doc_;
    std::string offer_words_;
    bool offer_shown_ = false;
    /// Delete autosaves was pressed once: the next press deletes.
    bool delete_asked_ = false;
    /// A copy was restored in this document: a Save spends every copy.
    bool restored_ = false;
    bool list_open_ = false;
};

}  // namespace skynet::editor
