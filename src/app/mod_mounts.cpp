#include "app/mod_mounts.h"

#include <cstddef>

#include "retroeng/core/vfs_path.h"
#include "retroeng/core/mod_order.h"

#include "app/app_paths.h"
#include "app/options.h"
#include "assets/mods/mod_content.h"
#include "formats/game_data.h"
#include "world/baking/block_store.h"

namespace skynet::app {

namespace {

/// The same names in the same order, whatever their case.
bool same(const std::vector<std::string>& a,
          const std::vector<std::string>& b) {
    if (a.size() != b.size()) {
        return false;
    }
    for (std::size_t i = 0; i < a.size(); ++i) {
        if (retroeng::vfs_path::lower_ascii(a[i]) !=
            retroeng::vfs_path::lower_ascii(b[i])) {
            return false;
        }
    }
    return true;
}

}  // namespace

void ModMounts::start(const Options& options) {
    folder_ = mods_folder(options);
    system_ = {
        baking::BlockStore::system_mod_name(formats::GameKind::SkyNet),
        baking::BlockStore::system_mod_name(formats::GameKind::FutureShock)};
    if (options.mod) {
        override_ = retroeng::ModOrder::parse(*options.mod);
    }
    if (override_ && !override_->empty()) {
        const std::vector<std::string> mounted =
            retroeng::ModOrder::effective({}, override_, system_);
        mods::ModContent::mount(folder_, mounted);
        mounted_ = mounted;
        tables_mounted_ = mounted;
    }
}

void ModMounts::apply(const std::vector<std::string>& list, bool tables) {
    // --mod / --no-mods gave this run's list: it stays as mounted.
    if (override_) {
        return;
    }

    const std::vector<std::string> want =
        retroeng::ModOrder::effective(list, std::nullopt, system_);
    const bool files = !same(want, mounted_);
    if (!files && !(tables && !same(want, tables_mounted_))) {
        return;
    }

    mods::ModContent::mount(folder_, want, tables);
    mounted_ = want;
    if (tables) {
        tables_mounted_ = want;
    }
}

void ModMounts::remount() {
    mods::ModContent::mount(folder_, mounted_, /*tables=*/false);
}

}  // namespace skynet::app
