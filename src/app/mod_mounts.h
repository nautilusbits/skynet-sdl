#pragma once

// The MODS screen's (or --mod's) mods mounted for their textures, models and
// tables (AppHost.cs's ApplyMods, GameMain.Run's mount): the mods folder, the
// two data sets' system mods (the baked maps, never user mods) and what
// ModContent has mounted.

#include <optional>
#include <string>
#include <vector>

namespace skynet::app {

struct Options;

class ModMounts {
public:
    /// The folder and the run's list (--mod / --no-mods), mounted when it
    /// names any.
    void start(const Options& options);
    /// The settings' `list`: its textures and models (a map's entry), and the
    /// tables too (a game's start, a MODS change on the title). The run's list
    /// stays as mounted.
    void apply(const std::vector<std::string>& list, bool tables);
    /// The mounted mods again, their files changed (the editor's play-test).
    void remount();

    const std::string& folder() const noexcept { return folder_; }
    const std::vector<std::string>& system() const noexcept { return system_; }
    const std::vector<std::string>& mounted() const noexcept {
        return mounted_;
    }

private:
    std::string folder_;
    std::vector<std::string> system_;
    /// --mod / --no-mods's list (none: the settings' MODS list).
    std::optional<std::vector<std::string>> override_;
    /// What ModContent has mounted: its files, and the tables' when they were
    /// taken.
    std::vector<std::string> mounted_;
    std::vector<std::string> tables_mounted_;
};

}  // namespace skynet::app
