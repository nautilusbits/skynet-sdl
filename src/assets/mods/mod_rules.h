#pragma once

// The game's rules over the engine's mods core (retroeng ModCatalog, ModOrder,
// ModStack; docs/modding.md): what a mod carries that the game reads, and the
// options every scan of the mods folder takes.
//
//   carry bit   rule                 the MODS screen says
//   Textures    {"textures", ""}     TEXTURES
//   Models      {"models", ""}       MODELS
//   Tables      {"tables", ".json"}  TABLES
//   Anything    {"", ""}             (not shown: every mod that opens mounts)

#include <string>
#include <vector>

#include "retroeng/core/mod_catalog.h"

namespace skynet::mods {

/// A bit of retroeng::ModEntry::carries: its rule's index in catalog_options().
enum class Carry : unsigned { Textures = 0, Models = 1, Tables = 2, Anything = 3 };

/// Whether `mod` holds a file `kind`'s rule matches.
bool carries(const retroeng::ModEntry& mod, Carry kind);

/// The scan's options: `system` names the system mods (the baked maps).
retroeng::CatalogOptions catalog_options(const std::vector<std::string>& system);

/// Every mod of `mods_dir` (retroeng::ModCatalog::scan with the game's rules).
std::vector<retroeng::ModEntry> scan_mods(const std::string& mods_dir,
                                          const std::vector<std::string>& system);

}  // namespace skynet::mods
