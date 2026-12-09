#pragma once

// Port of SkyNet.Edit/TitleArt.cs: the game's title picture (SKYNTRMP.IMG
// through SKYNTRMP.COL, the front archive's: Future Shock reads SkyNET's copy,
// as its menu does) as RGBA8 for the splash and Help > About; read from the
// player's data, never shipped.

#include <cstdint>
#include <optional>
#include <vector>

#include "formats/game_data.h"

namespace skynet::editor {

/// The picture's size and RGBA8 pixels (rows top-down).
struct TitleArtImage {
    int width = 0;
    int height = 0;
    std::vector<std::uint8_t> rgba;
};

class TitleArt {
public:
    /// The picture; nullopt when the data lacks it.
    static std::optional<TitleArtImage> load(formats::GameData& data);
};

}  // namespace skynet::editor
