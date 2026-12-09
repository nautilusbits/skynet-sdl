#pragma once

// The Mission panel's model, without ImGui: the open mission's vehicle, start
// and instances, each change one undo step of the document.
//
//   MissionPanel (ImGui) --> MissionForm --> EditorSession::edit_mission

#include <string>
#include <vector>

namespace skynet::missions {
class MissionFile;
}

namespace skynet::editor {

class EditorSession;
class MissionOpener;
class Selection;
class ShownLevel;

/// An instance's row: its id, map layer, group, music, vehicle (an index of
/// MissionForm::vehicles), whether it is shown or the start.
struct InstanceRow {
    std::string id;
    std::string layer;
    std::string group;
    std::string music;
    int vehicle = 0;
    bool shown = false;
    bool start = false;
};

class MissionForm {
public:
    /// An instance's vehicle: none ("-") or the mission table's modes.
    static constexpr const char* vehicles[] = {"-", "foot", "jeep", "hk"};
    static constexpr int vehicle_count = 4;

    MissionForm(EditorSession& session, ShownLevel& shown, Selection& selection,
                MissionOpener& opener);

    /// Why there are no fields ("Open a mission."); empty: they show.
    std::string missing() const;
    /// "Mission 1 (SkyNet), saved as <path>".
    std::string heading() const;

    /// The mission table's vehicle: 0 foot, 1 jeep, 2 hk (-1 none).
    int mode() const;
    void set_mode(int index);

    std::vector<std::string> instance_ids() const;
    std::string start_instance() const;
    int start_arrival() const;
    void set_start(const std::string& id);
    void set_arrival(int arrival);

    std::vector<InstanceRow> rows() const;
    /// A row clicked: selected, its level shown next.
    void show(const std::string& id);
    /// The cells set (an unchanged value is no step; empty clears).
    void set_group(const std::string& id, const std::string& text);
    void set_music(const std::string& id, const std::string& text);
    void set_vehicle(const std::string& id, int index);
    void remove(const std::string& id);

    /// Add instance: a new id and a map that loads.
    bool can_add(const std::string& id, int map) const;
    void add(const std::string& id, int map);

private:
    const missions::MissionFile* mission() const;

    EditorSession& session_;
    ShownLevel& shown_;
    Selection& selection_;
    MissionOpener& opener_;
};

}  // namespace skynet::editor
