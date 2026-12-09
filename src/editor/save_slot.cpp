#include "editor/save_slot.h"

#include <utility>

#include "assets/mods/mod_content.h"
#include "editor/editor_options.h"
#include "editor/editor_prefs.h"
#include "editor/save_target.h"

namespace skynet::editor {

SaveSlot::SaveSlot(std::string mods_dir, std::vector<std::string> system_mods)
    : mods_dir_(std::move(mods_dir)), system_mods_(std::move(system_mods)) {}

std::optional<std::string> SaveSlot::folder() const {
    if (!name_) {
        return std::nullopt;
    }
    std::string error;
    return folder_of(*name_, error);
}

std::optional<std::string> SaveSlot::folder_of(const std::string& name,
                                               std::string& error) const {
    return SaveTarget::folder(mods_dir_, name, system_mods_, error);
}

void SaveSlot::start(const EditorOptions& options, const EditorPrefs& prefs) {
    name_ = std::nullopt;
    if (!options.mod && prefs.save_mod) {
        std::string error;
        if (folder_of(*prefs.save_mod, error)) {
            name_ = prefs.save_mod;
        }
    }
    if (!name_) {
        name_ = SaveTarget::default_mod(mods_dir_, mods::ModContent::enabled(),
                                        system_mods_);
    }
    kept_ = name_;
}

void SaveSlot::use(const EditorPrefs& prefs) {
    std::string error;
    if (prefs.save_mod && folder_of(*prefs.save_mod, error)) {
        name_ = prefs.save_mod;
    }
    kept_ = prefs.save_mod;
}

bool SaveSlot::keep(EditorPrefs& prefs) {
    if (name_ == kept_) {
        return false;
    }
    prefs.save_mod = name_;
    kept_ = name_;
    return true;
}

}  // namespace skynet::editor
