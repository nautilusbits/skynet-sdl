#include "app/block_opening.h"

#include <chrono>
#include <exception>
#include <vector>

#include "retroeng/core/log.h"

#include "app/app_format.h"
#include "app/loading_screen.h"
#include "assets/missions/mission_table.h"
#include "core/load_progress.h"
#include "formats/game_data.h"
#include "storage/user_folder.h"
#include "world/baking/block_store.h"

namespace skynet::app {

namespace {

using retroeng::Log;

}  // namespace

std::unique_ptr<baking::BlockStore> open_blocks(formats::GameData& data,
                                                const std::string& mods_folder,
                                                LoadingScreen& loading) {
    // The data set's map blocks: the missing and stale ones baked first
    // ("PREPARING GAME DATA n/N" over the title), then the mods folder
    // mounted. Null (raw builds) when the mods folder cannot be mounted.
    auto store = std::make_unique<baking::BlockStore>(
        mods_folder, storage::cache_folder(), data);
    try {
        const std::chrono::steady_clock::time_point clock =
            std::chrono::steady_clock::now();
        // A slow full check (phone shared storage) shows its count; a quick
        // one shows nothing.
        LoadProgress checking(
            "CHECKING GAME DATA",
            [&loading, &clock](const LoadProgress& p) {
                if (LoadingScreen::is_long(ms_since(clock))) {
                    loading.draw(p.text(), p.fraction());
                }
            });
        const std::vector<int> stale = store->stale(
            false, nullptr, [&loading, &checking](int done, int total) {
                // A full check started: its screen at once, before its slow
                // first step.
                if (done == 0) {
                    checking.begin(total);
                    loading.draw(checking.text(), 0.0f);
                    return;
                }
                checking.step();
            });
        Log::info("Bake",
                  baking::BlockStore::system_mod_name(data.game()) +
                      ": " + std::to_string(stale.size()) +
                      " map blocks to bake (checked in " +
                      whole(ms_since(clock)) + " ms)");
        if (!stale.empty()) {
            loading.preparing(0, static_cast<int>(stale.size()));
            store->bake(stale, [&loading](int done, int total) {
                Log::info("Bake", "PREPARING GAME DATA " +
                                      std::to_string(done) + "/" +
                                      std::to_string(total));
                loading.preparing(done, total);
            });
        }
        const std::vector<missions::Mission> missions =
            store->stale_missions();
        Log::info("Bake",
                  baking::BlockStore::system_mod_name(data.game()) +
                      ": " + std::to_string(missions.size()) +
                      " mission files to generate");
        if (!missions.empty()) {
            store->bake_missions(missions);
        }
    } catch (const std::exception& error) {
        Log::warn("Bake", std::string("The map blocks cannot be written (") +
                              error.what() +
                              "): maps are built from the raw files");
    }

    try {
        store->mount();
    } catch (const std::exception& error) {
        Log::warn("Bake", std::string("The mods folder cannot be mounted (") +
                              error.what() + ")");
        return nullptr;
    }
    return store;
}

}  // namespace skynet::app
