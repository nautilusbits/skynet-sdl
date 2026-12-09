#pragma once

// Where the game runs from and what it opens there: its own folder, the data
// folder and the mods folder.

#include <filesystem>
#include <string>

#include "storage/data_root.h"

namespace skynet::app {

struct Options;

/// The folder the game runs from (AppContext.BaseDirectory); the mods folder
/// sits beside it.
std::filesystem::path executable_folder();

/// The game's data folder (storage::DataRoot): --data, else SKYNET_DATA, else
/// gamedata beside the program or the current folder, else `remembered` (the
/// settings' dataRoot), else the player picks it (--pick-data: at once) when
/// AppTools::can_ask.
storage::DataFound find_data(const Options& options,
                             const std::string& remembered);

/// --mods, else mods/ beside the program.
std::string mods_folder(const Options& options);

}  // namespace skynet::app
