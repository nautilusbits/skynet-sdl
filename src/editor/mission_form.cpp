#include "editor/mission_form.h"

#include <cstddef>
#include <cstdio>
#include <optional>
#include <string_view>
#include <utility>

#include "retroeng/core/world_definition.h"
#include "assets/missions/mission_file.h"
#include "assets/missions/mission_table.h"
#include "editor/editor_session.h"
#include "editor/mission_edits.h"
#include "editor/mission_opener.h"
#include "editor/selection.h"
#include "editor/shown_level.h"

namespace skynet::editor {

namespace {

std::string trim(std::string_view text) {
    const std::size_t first = text.find_first_not_of(" \t\r\n");
    if (first == std::string_view::npos) {
        return "";
    }
    const std::size_t last = text.find_last_not_of(" \t\r\n");
    return std::string(text.substr(first, last - first + 1));
}

/// The mission table's vehicle (`mode`) as its vehicles index ("foot" is 1).
std::optional<missions::PlayerMode> vehicle_of(int index) {
    switch (index) {
        case 1:
            return missions::PlayerMode::Foot;
        case 2:
            return missions::PlayerMode::Jeep;
        case 3:
            return missions::PlayerMode::Hk;
        default:
            return std::nullopt;
    }
}

/// Empty text clears the value.
std::optional<std::string> value_of(const std::string& text) {
    return text.empty() ? std::nullopt : std::optional<std::string>(text);
}

}  // namespace

MissionForm::MissionForm(EditorSession& session, ShownLevel& shown, Selection& selection,
                         MissionOpener& opener)
    : session_(session), shown_(shown), selection_(selection), opener_(opener) {}

const missions::MissionFile* MissionForm::mission() const {
    if (!session_.doc() || !session_.doc()->mission() || !session_.doc()->mission_path()) {
        return nullptr;
    }
    return session_.doc()->mission().get();
}

std::string MissionForm::missing() const {
    if (!session_.doc() || !session_.doc()->mission()) {
        return "Open a mission.";
    }
    if (!session_.doc()->mission_path()) {
        return "A deathmatch arena has no mission file.";
    }
    return "";
}

std::string MissionForm::heading() const {
    const missions::MissionFile* m = mission();
    if (m == nullptr) {
        return "";
    }
    char line[512];
    std::snprintf(line, sizeof line, "Mission %d (%s), saved as %s", m->number(),
                  missions::MissionFile::game_name(m->game()).c_str(),
                  session_.doc()->mission_path()->c_str());
    return line;
}

int MissionForm::mode() const {
    const missions::MissionFile* m = mission();
    if (m == nullptr) {
        return -1;
    }
    const std::string name = missions::MissionFile::mode_name(m->mode());
    for (int i = 0; i < vehicle_count; ++i) {
        if (name == vehicles[i]) {
            return i - 1;
        }
    }
    return -1;
}

void MissionForm::set_mode(int index) {
    const missions::MissionFile* m = mission();
    const std::optional<missions::PlayerMode> wanted = vehicle_of(index + 1);
    if (m == nullptr || !wanted || *wanted == m->mode()) {
        return;
    }
    const missions::PlayerMode next = *wanted;
    session_.edit_mission("Mission vehicle", [next](const missions::MissionFile& x) {
        return MissionEdits::set_mode(x, next);
    });
}

std::vector<std::string> MissionForm::instance_ids() const {
    std::vector<std::string> ids;
    if (const missions::MissionFile* m = mission()) {
        for (const retroeng::WorldInstance& i : m->world().instances()) {
            ids.push_back(i.id);
        }
    }
    return ids;
}

std::string MissionForm::start_instance() const {
    const missions::MissionFile* m = mission();
    return m != nullptr ? m->world().start().instance : std::string();
}

int MissionForm::start_arrival() const {
    const missions::MissionFile* m = mission();
    return m != nullptr ? m->world().start().arrival : 0;
}

void MissionForm::set_start(const std::string& id) {
    const missions::MissionFile* m = mission();
    if (m == nullptr || id == m->world().start().instance) {
        return;
    }
    const int arrival = m->world().start().arrival;
    session_.edit_mission("Start instance", [&](const missions::MissionFile& x) {
        return MissionEdits::set_start(x, id, arrival);
    });
}

void MissionForm::set_arrival(int arrival) {
    const missions::MissionFile* m = mission();
    if (m == nullptr || arrival == m->world().start().arrival) {
        return;
    }
    const std::string id = m->world().start().instance;
    session_.edit_mission("Start arrival", [&](const missions::MissionFile& x) {
        return MissionEdits::set_start(x, id, arrival);
    });
}

std::vector<InstanceRow> MissionForm::rows() const {
    std::vector<InstanceRow> rows;
    const missions::MissionFile* m = mission();
    if (m == nullptr) {
        return rows;
    }

    for (const retroeng::WorldInstance& instance : m->world().instances()) {
        InstanceRow row;
        row.id = instance.id;
        row.layer = instance.layer;
        row.group = instance.group.value_or("");
        const std::string* music = missions::MissionFile::music(instance);
        row.music = music != nullptr ? *music : std::string();
        const std::string* vehicle = instance.property(missions::MissionFile::vehicle_property);
        for (int i = 0; vehicle != nullptr && i < vehicle_count; ++i) {
            if (*vehicle == vehicles[i]) {
                row.vehicle = i;
                break;
            }
        }
        row.shown = instance.id == shown_.instance();
        row.start = instance.id == m->world().start().instance;
        rows.push_back(std::move(row));
    }
    return rows;
}

void MissionForm::show(const std::string& id) {
    if (id == shown_.instance()) {
        return;
    }
    selection_.select(OutlinerItem{id});
    opener_.show_next(id);
}

void MissionForm::set_group(const std::string& id, const std::string& text) {
    for (const InstanceRow& row : rows()) {
        if (row.id != id || row.group == text) {
            continue;
        }
        const std::optional<std::string> value = value_of(text);
        session_.edit_mission("Instance group", [&](const missions::MissionFile& x) {
            return MissionEdits::set_group(x, id, value);
        });
        return;
    }
}

void MissionForm::set_music(const std::string& id, const std::string& text) {
    for (const InstanceRow& row : rows()) {
        if (row.id != id || row.music == text) {
            continue;
        }
        const std::optional<std::string> value = value_of(text);
        session_.edit_mission("Instance music", [&](const missions::MissionFile& x) {
            return MissionEdits::set_property(x, id, missions::MissionFile::music_property, value);
        });
        return;
    }
}

void MissionForm::set_vehicle(const std::string& id, int index) {
    const missions::MissionFile* m = mission();
    if (m == nullptr || index < 0 || index >= vehicle_count) {
        return;
    }

    // The property as it is: none and "-" are the same.
    const retroeng::WorldInstance* instance = m->world().instance(id);
    const std::string* current =
        instance != nullptr ? instance->property(missions::MissionFile::vehicle_property) : nullptr;
    const std::optional<std::string> value =
        index == 0 ? std::nullopt : std::optional<std::string>(vehicles[index]);
    const bool same = (value == std::nullopt && current == nullptr) ||
                      (value && current && *value == *current);
    if (same) {
        return;
    }
    session_.edit_mission("Instance vehicle", [&](const missions::MissionFile& x) {
        return MissionEdits::set_property(x, id, missions::MissionFile::vehicle_property, value);
    });
}

void MissionForm::remove(const std::string& id) {
    session_.edit_mission("Remove instance", [&](const missions::MissionFile& x) {
        return MissionEdits::remove_instance(x, id);
    });
}

bool MissionForm::can_add(const std::string& id, int map) const {
    return !trim(id).empty() && session_.data()->load_map(map).has_value();
}

void MissionForm::add(const std::string& id, int map) {
    const std::string trimmed = trim(id);
    session_.edit_mission("Add instance", [&](const missions::MissionFile& x) {
        return MissionEdits::add_instance(x, trimmed, map);
    });
}

}  // namespace skynet::editor
