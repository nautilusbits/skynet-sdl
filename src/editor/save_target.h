#pragma once

// Port of SkyNet.Edit/SaveTarget.cs: where File > Save writes (editor plan step
// E6): a folder mod mods/<name>/; the system mods and every ZIP mod are
// read-only.

#include <optional>
#include <string>
#include <vector>

namespace skynet::editor {

class SaveTarget {
public:
    static constexpr const char* zip_read_only =
        "zip mods are read-only, save as a folder mod";

    /// The folder of mod `name` in `mods_dir`; null with the reason in `error`
    /// when the editor may not write there.
    static std::optional<std::string> folder(
        const std::string& mods_dir, std::string name,
        const std::vector<std::string>& system_mods, std::string& error);

    /// The mod name a folder picked in Save As's Browse stands for: `current`
    /// when it is the mods folder itself, the folder's name when it is a
    /// folder mod in it; null with the reason in `error` for anything else, a
    /// system mod included.
    static std::optional<std::string> browsed(
        const std::string& mods_dir, const std::string& picked,
        const std::string& current,
        const std::vector<std::string>& system_mods, std::string& error);

    /// The mod a plain Save goes to: the last (winning) of `enabled` when it is
    /// a folder mod; null when there is none (Save then asks for a name).
    static std::optional<std::string> default_mod(
        const std::string& mods_dir, const std::vector<std::string>& enabled,
        const std::vector<std::string>& system_mods);
};

}  // namespace skynet::editor
