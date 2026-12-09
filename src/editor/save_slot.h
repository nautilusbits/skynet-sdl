#pragma once

// The folder mod a plain Save writes to, in the mods folder.

#include <optional>
#include <string>
#include <vector>

namespace skynet::editor {

class EditorPrefs;
struct EditorOptions;

class SaveSlot {
public:
    SaveSlot(std::string mods_dir, std::vector<std::string> system_mods);

    const std::string& mods_dir() const { return mods_dir_; }
    const std::vector<std::string>& system_mods() const { return system_mods_; }

    /// The folder mod a plain Save writes to; null: it asks for a name.
    const std::optional<std::string>& name() const { return name_; }
    void set_name(const std::string& name) { name_ = name; }

    /// Where Save writes (the folder mod), or null.
    std::optional<std::string> folder() const;

    /// The folder of mod `name`; null and the reason in `error`.
    std::optional<std::string> folder_of(const std::string& name,
                                         std::string& error) const;

    /// The mod at the start: the file's while it is still a folder mod (the
    /// command line's mods win), else the last enabled folder mod.
    void start(const EditorOptions& options, const EditorPrefs& prefs);

    /// The mod of preferences put in place (Reset settings, the pref command).
    void use(const EditorPrefs& prefs);

    /// The mod into the preferences; true when it changed since the start.
    bool keep(EditorPrefs& prefs);

private:
    std::string mods_dir_;
    std::vector<std::string> system_mods_;
    std::optional<std::string> name_;
    /// What the file holds for this run (the command line's when it set it):
    /// only a change from this is written.
    std::optional<std::string> kept_;
};

}  // namespace skynet::editor
