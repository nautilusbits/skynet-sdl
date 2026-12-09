#include "assets/mods/mod_rules.h"

namespace skynet::mods {

bool carries(const retroeng::ModEntry& mod, Carry kind) {
    return (mod.carries & (1u << static_cast<unsigned>(kind))) != 0;
}

retroeng::CatalogOptions catalog_options(const std::vector<std::string>& system) {
    // In Carry's order: the bit of rule i is 1 << i.
    retroeng::CatalogOptions options;
    options.system = system;
    options.carry = {{"textures", ""}, {"models", ""}, {"tables", ".json"}, {"", ""}};
    return options;
}

std::vector<retroeng::ModEntry> scan_mods(const std::string& mods_dir,
                                          const std::vector<std::string>& system) {
    return retroeng::ModCatalog::scan(mods_dir, catalog_options(system));
}

}  // namespace skynet::mods
