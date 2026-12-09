#pragma once

// Port of AppHost.OpenBlocks: a data set's map blocks and missions, the missing
// and stale ones baked first, then the mods folder mounted.

#include <memory>
#include <string>

namespace skynet::baking {
class BlockStore;
}
namespace skynet::formats {
class GameData;
}

namespace skynet::app {

class LoadingScreen;

/// Null (raw builds) when the mods folder cannot be mounted.
std::unique_ptr<baking::BlockStore> open_blocks(formats::GameData& data,
                                                const std::string& mods_folder,
                                                LoadingScreen& loading);

}  // namespace skynet::app
