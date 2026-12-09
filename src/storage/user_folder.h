#pragma once

// Where the player's files live: the engine's folders (beside the exe when it
// can be written, else the user's application data) under the game's name.
// Paths are UTF-8.

#include <string>

namespace skynet::storage {

/// The player's files (the settings, the console history, the saves): the
/// exe's folder when it can be written; else app_data_folder().
std::string user_folder();

/// Android: the SkyNET folder played in place (DataSetup) becomes the user
/// folder for the rest of the run. Set once, before anything reads it.
void set_user_folder(std::string folder);

/// %APPDATA%/SkyNET-Cpp (XDG config on Linux): the fallback.
std::string app_data_folder();

/// user_folder()'s cache/: what the game generates.
std::string cache_folder();

}  // namespace skynet::storage
