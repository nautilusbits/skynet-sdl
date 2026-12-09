#include "editor/mod_mounts.h"

#include <algorithm>
#include <cctype>
#include "assets/mods/mod_content.h"
#include "editor/editor_options.h"
#include "editor/editor_prefs.h"
#include "editor/prefs_file.h"
#include "editor/save_slot.h"

namespace skynet::editor {

namespace {

bool contains_ignore_case(const std::vector<std::string>& names,
                          const std::string& name) {
    return std::any_of(
        names.begin(), names.end(), [&name](const std::string& other) {
            return other.size() == name.size() &&
                   std::equal(
                       other.begin(), other.end(), name.begin(),
                       [](char a, char b) {
                           return std::tolower(static_cast<unsigned char>(a)) ==
                                  std::tolower(static_cast<unsigned char>(b));
                       });
        });
}

}  // namespace

ModMounts::ModMounts(const EditorOptions& options, EditorPrefs& prefs,
                     PrefsFile& prefs_file, const SaveSlot& save_slot)
    : options_(options),
      prefs_(prefs),
      prefs_file_(prefs_file),
      save_slot_(save_slot) {}

void ModMounts::mount_on_top(const std::string& name) {
    std::vector<std::string> enabled = mods::ModContent::enabled();
    if (!contains_ignore_case(enabled, name)) {
        enabled.push_back(name);
        if (!options_.mod) {
            prefs_.mods = enabled;
            prefs_file_.save();
        }
    }
    mount(enabled);
}

void ModMounts::mount_save_mod() {
    if (save_slot_.name()) {
        mount_on_top(*save_slot_.name());
    }
}

std::vector<std::string> ModMounts::save_robot_models(
    const std::string& folder) {
    if (!robot_models_.dirty()) {
        return {};
    }

    robot_models_.mod_folder = folder;
    return robot_models_.save();
}

void ModMounts::mount(const std::vector<std::string>& enabled) {
    std::vector<retroeng::ModOverlay> overlays;
    if (robot_models_.dirty() && save_slot_.name()) {
        overlays.push_back(robot_models_.overlay(*save_slot_.name()));
    }
    mods::ModContent::mount(save_slot_.mods_dir(), enabled, true, overlays);
}

}  // namespace skynet::editor
