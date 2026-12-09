#pragma once

// The unsaved-edits question: an open or the exit waits for Save or Discard.

#include <functional>
#include <optional>

#include "editor/editor_session.h"

namespace skynet::editor {

class EditorSession;
class MissionOpener;
class MissionSave;
class SaveSlot;

class UnsavedPrompt {
public:
    UnsavedPrompt(EditorSession& session, SaveSlot& save_slot,
                  MissionOpener& opener, MissionSave& save);

    /// Asks before opening when the document has unsaved edits.
    void request_open(const OpenTarget& target);
    void request_exit();
    /// Unsaved edits: the open or exit waits for Discard.
    void draw();

    /// The window's close: with unsaved edits it asks first, a second close
    /// goes; true when it goes.
    bool close_window();
    /// The editor ends without asking.
    void quit() { quit_ = true; }
    bool quitting() const { return quit_; }
    /// The open that waits, no longer asked for; null: none.
    std::optional<OpenTarget> take_open();

    /// Discard answered: the edits are dropped (their autosaves go too).
    std::function<void()> discarded;

private:
    /// The unsaved-edits question answered (nothing): the flags cleared.
    void close();

    EditorSession& session_;
    SaveSlot& save_slot_;
    MissionOpener& opener_;
    MissionSave& save_;
    /// The open or exit waiting for the unsaved edits' answer.
    std::optional<OpenTarget> ask_open_;
    bool ask_shown_ = false;
    bool ask_exit_ = false;
    bool quit_ = false;
};

}  // namespace skynet::editor
