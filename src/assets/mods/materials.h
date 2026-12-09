#pragma once

// Port of SkyNet.Game/Mods/Materials.cs: the materials in effect
// (MaterialTable): the game's shipped table (assets/materials/skynet.json or
// futureshock.json, embedded), then each mounted mod's materials.json in load
// order, a later one winning key by key. A mod's file that does not read is
// logged under [Mods] and left out.
//
//   shipped -> over(mod 1) -> over(mod 2) ... -> resolve(bank, record)
//     -> TextureStore -> Renderer::set_surface

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "formats/game_data.h"
#include "assets/mods/material_table.h"

namespace retroeng {
class VirtualFileSystem;
}

namespace skynet::mods {

class Materials {
public:
    /// The table for `game` over the mounted mods (ModContent::files()).
    static MaterialTable current(formats::GameKind game);

    /// The table for `game` over the files of `mods` (tests and tools).
    static MaterialTable current(formats::GameKind game,
                                 const retroeng::VirtualFileSystem* mods);

    /// Reads the files again at the next current() (a mod's file was written).
    static void invalidate();

    /// The game's own table; empty when it ships none.
    static MaterialTable shipped(formats::GameKind game);

    /// The game's shipped table's resource name
    /// ("materials/skynet.json"); nullopt when there is none.
    static std::optional<std::string> shipped_resource(
        formats::GameKind game);

    /// `shipped` with each mod's file of `mods` over it, the lowest in the load
    /// order first.
    static MaterialTable stack(const MaterialTable& shipped,
                               const retroeng::VirtualFileSystem* mods);
};

}  // namespace skynet::mods
