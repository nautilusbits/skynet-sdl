#pragma once

// Port of SkyNet.Game/Storage/KnownData.cs: the data releases the port is
// known to play right, per game: each release's MDMD*.BSA archives
// (DataVersions). A player's unknown release is added here from the sizes and
// hashes the log lists.

#include <vector>

#include "formats/game_data.h"
#include "storage/data_versions.h"

namespace skynet::storage {

class KnownData {
public:
    /// `game`'s known releases; none for GameKind::None.
    static const std::vector<DataRelease>& of(formats::GameKind game);
};

}  // namespace skynet::storage
