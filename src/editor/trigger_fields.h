#pragma once

// Details' trigger tools' model, without ImGui: the selected record's link (act,
// next, destroy, state), its chain and its exit, each change one undo step of
// the document.
//
//   TriggerSection (ImGui) --> TriggerFields --> EditDocument, edit_mission

#include <optional>
#include <string>
#include <vector>

namespace retroeng {
struct WorldLink;
}
namespace skynet::formats {
class MapFile;
struct MapEntity;
}  // namespace skynet::formats

namespace skynet::editor {

class EditorSession;
class Selection;
class ShownLevel;
class TransformTool;
struct ViewClick;

/// The selected entity of the shown level: its instance, layer and map.
struct TriggerSubject {
    std::string instance;
    std::string layer;
    const formats::MapEntity* entity = nullptr;
    const formats::MapFile* map = nullptr;
};

/// The subject's chain: its records' keys, where it is, how many lead in, and
/// whether the last leads back into it.
struct TriggerChain {
    std::vector<int> records;
    int at = 0;
    int incoming = 0;
    bool loop = false;
};

/// The subject's exit: its mission link (null: none), whether its act is the
/// exit's, whether the mission can be edited.
struct TriggerExit {
    const retroeng::WorldLink* link = nullptr;
    bool exit_act = false;
    bool editable = false;
};

class TriggerFields {
public:
    TriggerFields(EditorSession& session, ShownLevel& shown, Selection& selection,
                  ViewClick& click, TransformTool& transform);

    /// None: no entity of the shown level selected.
    std::optional<TriggerSubject> subject() const;
    std::string label(const TriggerSubject& s) const;

    // ---- the link ------------------------------------------------------------

    bool marker(const TriggerSubject& s) const;
    /// A mesh without a link record (Add link record).
    bool no_link(const TriggerSubject& s) const;
    void add_link(const TriggerSubject& s);
    /// "act <name>"; the acts whose name holds `filter` (any case).
    static std::string act_label(int act);
    static std::vector<int> acts(const std::string& filter);
    void set_act(const TriggerSubject& s, int act);
    void set_next(const std::string& layer, int key, int next);
    /// Pick in view: on while the next click sets the subject's next.
    bool picking(const TriggerSubject& s) const;
    void toggle_pick(const TriggerSubject& s);
    /// next names a record the map does not have.
    bool next_lost(const TriggerSubject& s) const;
    /// A mesh's link record: destroy type and param.
    bool destroys(const TriggerSubject& s) const;
    void set_destroy_type(const TriggerSubject& s, int value);
    void set_destroy_param(const TriggerSubject& s, int value);
    void set_state(const TriggerSubject& s, int state);
    /// The state byte's bits in words: armed (bit 0), shot (2), death (4), wall
    /// button (8), walk-on pad (0x10).
    static std::string state_text(int state);

    // ---- the chain -----------------------------------------------------------

    TriggerChain chain(const TriggerSubject& s) const;
    /// A chain row: its arrow and the record's label.
    std::string chain_label(const TriggerSubject& s, int index, int key) const;
    void select_record(int key);

    // ---- the exit ------------------------------------------------------------

    TriggerExit exit(const TriggerSubject& s) const;
    /// "Exit: no mission link (the record's own MAP.210, set 1)".
    static std::string unlinked_text(const TriggerSubject& s);
    void add_exit(const TriggerSubject& s);
    /// The targets offered: (back), (closed), the instances; the one set.
    std::vector<std::string> exit_choices() const;
    static std::string exit_target(const retroeng::WorldLink& link);
    void set_exit_target(const retroeng::WorldLink& link, const std::string& choice);
    void set_exit_arrival(const retroeng::WorldLink& link, int arrival);
    void remove_exit(const retroeng::WorldLink& link);

private:
    EditorSession& session_;
    ShownLevel& shown_;
    Selection& selection_;
    ViewClick& click_;
    TransformTool& transform_;
};

}  // namespace skynet::editor
