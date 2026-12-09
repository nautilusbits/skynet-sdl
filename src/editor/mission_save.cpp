#include "editor/mission_save.h"

#include <cstddef>
#include <exception>
#include <optional>
#include <vector>

#include "retroeng/core/log.h"
#include "editor/editor_session.h"
#include "editor/editor_tables.h"
#include "editor/level_terrain.h"
#include "editor/mod_mounts.h"
#include "editor/save_slot.h"
#include "editor/tables_window.h"

namespace skynet::editor {

namespace {

std::string trim(std::string text) {
    const std::size_t first = text.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) {
        return "";
    }
    const std::size_t last = text.find_last_not_of(" \t\r\n");
    return text.substr(first, last - first + 1);
}

}  // namespace

MissionSave::MissionSave(EditorSession& session, SaveSlot& save_slot,
                         EditorTables& tables, LevelTerrain& terrain,
                         ModMounts& mods)
    : session_(session),
      save_slot_(save_slot),
      tables_(tables),
      terrain_(terrain),
      mods_(mods) {}

bool MissionSave::save() {
    if (tables_.window() != nullptr && tables_.window()->dirty() &&
        save_slot_.name()) {
        retroeng::Log::info("Edit", tables_.window()->save());
    }

    if (!session_.doc()) {
        return robots_only();
    }

    if (!save_slot_.name()) {
        ask_name();
        return false;
    }
    return save_to(*save_slot_.name(), false);
}

bool MissionSave::unsaved_tables() const {
    return tables_.window() != nullptr && tables_.window()->dirty();
}

bool MissionSave::save_to(const std::string& name, bool all) {
    const std::string trimmed = trim(name);
    if (!session_.doc()) {
        return false;
    }

    std::string error;
    const std::optional<std::string> folder =
        save_slot_.folder_of(trimmed, error);
    if (!folder) {
        retroeng::Log::error("Edit", "Not saved: " + error);
        return false;
    }

    std::vector<std::string> written;
    try {
        // The terrains first: the document's save marks the shared history
        // saved.
        written = terrain_.save(*folder);
        const std::vector<std::string> doc_written =
            session_.doc()->save(*folder, all);
        written.insert(written.end(), doc_written.begin(), doc_written.end());
        const std::vector<std::string> robot_written =
            mods_.save_robot_models(*folder);
        written.insert(written.end(), robot_written.begin(),
                       robot_written.end());
    } catch (const std::exception& e) {
        retroeng::Log::error("Edit",
                             "Not saved to " + *folder + ": " + e.what());
        return false;
    }

    save_slot_.set_name(trimmed);
    if (written.empty()) {
        retroeng::Log::info("Edit",
                            "Saved to " + trimmed + ": nothing had changed");
    } else {
        std::string list;
        for (const std::string& path : written) {
            if (!list.empty()) {
                list += ", ";
            }
            list += path;
        }
        retroeng::Log::info("Edit", "Saved to " + *folder + ": " + list);
    }

    // Mounted again (on top when it was off): what was written resolves from
    // its files now.
    mods_.mount_on_top(trimmed);
    if (saved) {
        saved();
    }
    return true;
}

bool MissionSave::robots_only() {
    const std::optional<std::string> folder = save_slot_.folder();
    if (!mods_.robot_models().dirty() || !folder) {
        return false;
    }

    try {
        const std::vector<std::string> written =
            mods_.save_robot_models(*folder);
        std::string list;
        for (const std::string& path : written) {
            if (!list.empty()) {
                list += ", ";
            }
            list += path;
        }
        retroeng::Log::info("Edit", "Saved to " + *folder + ": " + list);
        return true;
    } catch (const std::exception& e) {
        retroeng::Log::error("Edit",
                             "Not saved to " + *folder + ": " + e.what());
        return false;
    }
}

}  // namespace skynet::editor
