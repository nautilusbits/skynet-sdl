#pragma once

// Play > Preview's Inspect overlay, the model: what is on (kept in the editor
// prefs), the `inspect` console command, and what the overlay shows of the
// running session this frame - the F12 overlay's lines (GameLines) and the
// labels (InspectLabels). InspectWindow draws it; neither reaches into the
// other.
//
//   prefs <--> InspectModel <-- inspect command (preview console)
//                  |   ^            checkboxes (InspectWindow)
//    collect(session)  |
//                  v   |
//          info(), labels() --> InspectWindow (ImGui, projected)

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "editor/inspect_labels.h"
#include "editor/level_entry.h"
#include "ui/devtools/game_lines.h"

namespace retroeng::commands {
class CommandRegistry;
}
namespace skynet::campaign {
class DestructionTable;
class GameSession;
}
namespace skynet::devtools {
class ObjectivePointer;
}

namespace skynet::editor {

class EditorPrefs;

/// A part of the overlay with its own toggle.
enum class InspectPart {
    /// The F12 overlay's lines and its objective pointer.
    Info,
    Robots,
    /// Dead robots too (with Robots).
    Dead,
    /// Labels at the destructible records.
    Destructibles,
    /// Labels at the records the player sets off, lines along their chains.
    Triggers,
    /// The Inspect window.
    Window,
};

enum class Toggle {
    Off,
    On,
};

class InspectModel {
public:
    /// `changed`: a toggle changed (the prefs are to be written).
    InspectModel(EditorPrefs& prefs, std::function<void()> changed);
    ~InspectModel();

    InspectModel(const InspectModel&) = delete;
    InspectModel& operator=(const InspectModel&) = delete;

    bool on(InspectPart part) const;
    void set(InspectPart part, Toggle to);
    /// Labels farther than this from the soldier are left out.
    float distance() const;
    void set_distance(float units);

    /// The window takes the mouse (the preview frees the cursor); for this
    /// preview only.
    bool interactive() const { return interactive_; }
    void set_interactive(Toggle to) { interactive_ = to == Toggle::On; }
    /// The preview's game holds still (no ticks) while the window has the
    /// cursor: what is read stays put; F8 again plays on.
    bool pauses() const { return interactive_; }

    /// "inspect", "inspect robots on", "inspect distance 3000", ...
    void register_commands(retroeng::commands::CommandRegistry& registry);
    /// The toggles in one line ("inspect: info on, robots off, ...").
    std::string status() const;

    /// A preview starts: the pointer's search and the lines start over, the
    /// window lets the mouse go.
    void start();
    /// This frame's lines and labels of `session`.
    void collect(campaign::GameSession& session);

    /// A robot's label is shown (its toggles and distance).
    bool keeps(const RobotFacts& facts) const;
    /// A record's label of `part` (Destructibles, Triggers) at `distance`
    /// is shown.
    bool keeps(InspectPart part, float distance) const;

    const std::vector<std::string>& info() const { return info_; }
    const std::vector<InspectLabel>& labels() const { return labels_; }

private:
    void collect_info(campaign::GameSession& session);
    void collect_robots(campaign::GameSession& session);
    void collect_records(campaign::GameSession& session);
    bool& flag(InspectPart part) const;

    EditorPrefs& prefs_;
    std::function<void()> changed_;
    bool interactive_ = false;
    std::unique_ptr<devtools::ObjectivePointer> pointer_;
    devtools::ObjectiveReport objectives_;
    /// The session clock at the last lines and the last pointer search (< 0:
    /// due now).
    float lines_at_ = -1.0f;
    float pointer_at_ = -1.0f;
    std::vector<std::string> info_;
    std::vector<InspectLabel> labels_;
    /// The running map's labelled records, and the map entry they were read
    /// for (another entry or a restart: read again).
    RecordIndex records_;
    LevelEntry records_of_;
    /// What destroyed records drop, read once.
    std::unique_ptr<campaign::DestructionTable> destruction_;
};

}  // namespace skynet::editor
