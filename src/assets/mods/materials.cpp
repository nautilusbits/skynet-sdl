#include "assets/mods/materials.h"

#include <atomic>
#include <mutex>

#include "retroeng/core/json.h"
#include "retroeng/core/log.h"
#include "retroeng/core/vfs_path.h"
#include "retroeng/core/virtual_file_system.h"
#include "data/game_tables.h"
#include "assets/mods/mod_content.h"

namespace skynet::mods {

namespace {

/// The stack and what it was made from, as one reference: read from any thread.
struct Loaded {
    MaterialTable table;
    const retroeng::VirtualFileSystem* from = nullptr;
    formats::GameKind game = formats::GameKind::None;
    int version = 0;
};

std::mutex& box_mutex() {
    static std::mutex mutex;
    return mutex;
}

std::shared_ptr<const Loaded>& box() {
    static std::shared_ptr<const Loaded> value;
    return value;
}

std::atomic<int>& version() {
    static std::atomic<int> value{0};
    return value;
}

}  // namespace

MaterialTable Materials::current(formats::GameKind game) {
    const std::shared_ptr<retroeng::VirtualFileSystem> files =
        ModContent::files();
    return current(game, files.get());
}

MaterialTable Materials::current(formats::GameKind game,
                                 const retroeng::VirtualFileSystem* mods) {
    const int at_version = version().load();
    {
        std::lock_guard<std::mutex> lock(box_mutex());
        const std::shared_ptr<const Loaded>& cached = box();
        if (cached != nullptr && cached->from == mods &&
            cached->game == game && cached->version == at_version) {
            return cached->table;
        }
    }

    std::shared_ptr<Loaded> loaded = std::make_shared<Loaded>();
    loaded->table = stack(shipped(game), mods);
    loaded->from = mods;
    loaded->game = game;
    loaded->version = at_version;
    {
        std::lock_guard<std::mutex> lock(box_mutex());
        box() = loaded;
    }
    return loaded->table;
}

void Materials::invalidate() { version().fetch_add(1); }

MaterialTable Materials::shipped(formats::GameKind game) {
    const std::optional<std::vector<std::uint8_t>> bytes =
        data::GameTables::material_bytes(game);
    if (!bytes) {
        return MaterialTable{};
    }
    return MaterialTable::parse(formats::ByteSpan{*bytes});
}

std::optional<std::string> Materials::shipped_resource(
    formats::GameKind game) {
    switch (game) {
        case formats::GameKind::SkyNet:
            return std::string("materials/skynet.json");
        case formats::GameKind::FutureShock:
            return std::string("materials/futureshock.json");
        case formats::GameKind::None:
            return std::nullopt;
    }
    return std::nullopt;
}

MaterialTable Materials::stack(const MaterialTable& shipped,
                               const retroeng::VirtualFileSystem* mods) {
    MaterialTable table = shipped;
    if (mods == nullptr) {
        return table;
    }

    const std::string path =
        retroeng::vfs_path::normalize(MaterialTable::file_name);
    const std::vector<std::shared_ptr<retroeng::VfsMountInfo>> mounts =
        mods->mounts();
    for (auto it = mounts.rbegin(); it != mounts.rend(); ++it) {
        const std::shared_ptr<retroeng::VfsMountInfo>& mount = *it;
        if (mount == nullptr || mount->mount == nullptr) {
            continue;
        }
        try {
            const std::optional<std::vector<std::uint8_t>> bytes =
                mount->mount->try_read_all_bytes(path);
            if (bytes) {
                table = table.over(MaterialTable::parse(
                    formats::ByteSpan{*bytes}));
            }
        } catch (const std::exception& e) {
            retroeng::Log::warn("Mods", mount->name + ":" + path + ": " +
                                            e.what() + "; left out");
        } catch (...) {
            retroeng::Log::warn("Mods", mount->name + ":" + path +
                                            ": does not read; left out");
        }
    }
    return table;
}

}  // namespace skynet::mods
