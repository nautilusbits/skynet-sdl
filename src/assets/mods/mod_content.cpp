#include "assets/mods/mod_content.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <filesystem>
#include <map>
#include <mutex>
#include <set>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "retroeng/core/mod_stack.h"
#include "retroeng/core/job_system.h"
#include "retroeng/core/load_hitches.h"
#include "retroeng/core/log.h"
#include "retroeng/core/vfs_path.h"
#include "retroeng/core/virtual_file_system.h"
#include "retroeng/platform/png_image.h"
#include "retroeng/render/srgb.h"
#include "data/game_tables.h"
#include "assets/mods/hd_detail.h"
#include "assets/mods/map_layer.h"
#include "assets/mods/map_terrains.h"
#include "assets/mods/materials.h"
#include "assets/mods/mod_maps.h"
#include "assets/mods/mod_rules.h"
#include "assets/missions/mod_missions.h"
#include "assets/mods/model_replacement.h"
#include "assets/mods/relief_maps.h"
#include "assets/mods/robot_replacement.h"

namespace skynet::mods {

namespace {

using retroeng::VirtualFileSystem;

bool ends_with_json_lower(std::string_view path) {
    if (path.size() < 5) {
        return false;
    }
    return retroeng::vfs_path::lower_ascii(path.substr(path.size() - 5)) ==
           ".json";
}

/// Path.GetFileNameWithoutExtension: the name after the last separator, up to
/// its last dot.
std::string stem_of(std::string_view path) {
    const std::size_t slash = path.find_last_of("/\\");
    const std::string_view file =
        slash == std::string_view::npos ? path : path.substr(slash + 1);
    const std::size_t dot = file.find_last_of('.');
    return std::string(dot == std::string_view::npos ? file
                                                     : file.substr(0, dot));
}

/// Three digits, zero padded ("007"; C#'s D3).
std::string three_digits(int value) {
    const bool negative = value < 0;
    unsigned magnitude = static_cast<unsigned>(value);
    if (negative) {
        magnitude = 0u - magnitude;
    }
    std::string digits = std::to_string(magnitude);
    while (digits.size() < 3) {
        digits.insert(digits.begin(), '0');
    }
    return negative ? "-" + digits : digits;
}

struct CaseInsensitiveLess {
    bool operator()(const std::string& left, const std::string& right) const {
        return retroeng::vfs_path::lower_ascii(left) <
               retroeng::vfs_path::lower_ascii(right);
    }
};

using DecodedTextures =
    std::map<TextureKey, std::shared_ptr<const HdTexture>>;

struct ModelCache {
    std::mutex gate;
    std::map<std::string, std::shared_ptr<const ModelReplacement>,
             CaseInsensitiveLess>
        values;
};

struct RobotCache {
    std::mutex gate;
    std::map<std::string, std::shared_ptr<const RobotReplacement>,
             CaseInsensitiveLess>
        values;
};

/// What is mounted, published as one snapshot.
struct Mounted {
    std::shared_ptr<VirtualFileSystem> files;
    std::shared_ptr<VirtualFileSystem> tables;
    std::vector<std::string> enabled;
    std::vector<std::string> tables_from;
    bool has_textures = false;
    bool has_models = false;

    mutable std::mutex texture_gate;
    mutable DecodedTextures textures;
    std::shared_ptr<ModelCache> models = std::make_shared<ModelCache>();
    std::shared_ptr<RobotCache> robots = std::make_shared<RobotCache>();
};

std::shared_ptr<const Mounted> make_empty() {
    return std::make_shared<Mounted>();
}

struct State {
    std::mutex gate;
    std::shared_ptr<const Mounted> mounted = make_empty();
    /// DETAIL's HD texture size (ModContent::detail(); HIGH until the game says
    /// otherwise).
    Detail detail = Detail::High;
};

State& state() {
    static State instance;
    return instance;
}

/// The HD textures handed to the GPU (Handed) until the next TrimHanded.
struct Handed {
    std::mutex gate;
    std::set<TextureKey> keys;
};

Handed& handed_state() {
    static Handed instance;
    return instance;
}

std::shared_ptr<const Mounted> now() {
    std::lock_guard lock(state().gate);
    return state().mounted;
}

/// Replaces the snapshot only when it is still `expected`: a mount meanwhile
/// has its own, empty, cache.
bool publish_if(const std::shared_ptr<const Mounted>& expected,
                std::shared_ptr<const Mounted> next) {
    std::lock_guard lock(state().gate);
    if (state().mounted != expected) {
        return false;
    }
    state().mounted = std::move(next);
    return true;
}

std::string join(const std::vector<std::string>& values,
                 std::string_view separator) {
    std::string result;
    for (const std::string& value : values) {
        if (!result.empty()) {
            result += separator;
        }
        result += value;
    }
    return result;
}

const char* detail_name(Detail detail) {
    switch (detail) {
        case Detail::Low:
            return "LOW";
        case Detail::Medium:
            return "MED";
        default:
            return "HIGH";
    }
}

/// A byte stored so the colour texture's sRGB decode gives it back (byte / 255)
/// as read.
const std::array<std::uint8_t, 256>& srgb_encode() {
    static const std::array<std::uint8_t, 256> table = [] {
        std::array<std::uint8_t, 256> encoded{};
        for (int value = 0; value < 256; ++value) {
            encoded[static_cast<std::size_t>(value)] =
                retroeng::render::srgb::from_linear(value / 255.0f);
        }
        return encoded;
    }();
    return table;
}

/// The HD texture's relief layer from its normal and roughness maps, when the
/// mod has both at the texture's size (those in the file), shrunk by `divisor`
/// as the colour was.
std::optional<std::vector<std::uint8_t>> relief(
    const std::optional<std::vector<std::uint8_t>>& normal_bytes,
    const std::optional<std::vector<std::uint8_t>>& rough_bytes, int bank,
    int record, int width, int height, int divisor) {
    if (!normal_bytes || !rough_bytes) {
        return std::nullopt;
    }

    std::optional<retroeng::platform::RgbaImage> normal =
        retroeng::platform::decode_png(*normal_bytes);
    std::optional<retroeng::platform::RgbaImage> rough =
        retroeng::platform::decode_png(*rough_bytes);
    if (!normal || !rough || normal->width != width ||
        normal->height != height || rough->width != width ||
        rough->height != height) {
        retroeng::Log::warn(
            "Textures", ModContent::texture_path(bank, record) +
                            ": its relief maps do not read or do not match "
                            "its size");
        return std::nullopt;
    }

    hd_detail::DetailImage normals = hd_detail::shrink(
        hd_detail::DetailImage{normal->width, normal->height,
                               std::move(normal->rgba)},
        divisor, hd_detail::Texels::Normal);
    const hd_detail::DetailImage roughness = hd_detail::shrink(
        hd_detail::DetailImage{rough->width, rough->height,
                               std::move(rough->rgba)},
        divisor, hd_detail::Texels::Data);

    const std::array<std::uint8_t, 256>& encode = srgb_encode();
    std::vector<std::uint8_t>& result = normals.rgba;
    for (std::size_t i = 0; i + 3 < result.size(); i += 4) {
        result[i] = encode[result[i]];
        result[i + 1] = encode[result[i + 1]];
        result[i + 2] = encode[result[i + 2]];
        result[i + 3] = roughness.rgba[i];
    }
    return std::move(result);
}

/// The divisor of a `w` x `h` HD texture at `detail` over a record `width` wide
/// (0 or no whole scale: 1).
int shrink_by(int w, int h, int width, Detail detail) {
    if (width <= 0 || w % width != 0) {
        return 1;
    }

    const int f = hd_detail::factor(w / width, detail);
    return h % f == 0 ? f : 1;
}

/// The PNG decoded, made premultiplied (or opaque: alpha ignored, as an opaque
/// face shows the stored RGB where the record has index 0), shrunk by `detail`
/// while still a whole multiple of the record's width.
std::shared_ptr<HdTexture> decode(
    const std::vector<std::uint8_t>& bytes,
    const std::optional<std::vector<std::uint8_t>>& normal,
    const std::optional<std::vector<std::uint8_t>>& rough,
    const TextureKey& key, Detail detail) {
    const std::string path =
        ModContent::texture_path(key.bank, key.record);
    std::optional<retroeng::platform::RgbaImage> image =
        retroeng::platform::decode_png(bytes);
    if (!image) {
        retroeng::Log::warn("Textures", path + ": not a PNG SDL can read");
        return nullptr;
    }

    const int shrink = shrink_by(image->width, image->height, key.width,
                                 detail);
    hd_detail::DetailImage shrunk = hd_detail::shrink(
        hd_detail::DetailImage{image->width, image->height,
                               std::move(image->rgba)},
        shrink, key.opaque ? hd_detail::Texels::Opaque
                           : hd_detail::Texels::Colour);
    premultiply(shrunk.rgba, key.opaque);

    auto texture = std::make_shared<HdTexture>();
    texture->width = shrunk.width;
    texture->height = shrunk.height;
    texture->rgba = std::move(shrunk.rgba);
    if (std::optional<std::vector<std::uint8_t>> maps = relief(
            normal, rough, key.bank, key.record, texture->width * shrink,
            texture->height * shrink, shrink)) {
        texture->relief = std::move(*maps);
    }
    return texture;
}

/// A record's HD texture decoded from its PNGs; null: none.
std::shared_ptr<const HdTexture> load(VirtualFileSystem& vfs,
                                      const TextureKey& key, Detail detail) {
    const std::string path = ModContent::texture_path(key.bank, key.record);
    const std::optional<std::vector<std::uint8_t>> bytes =
        vfs.try_read_all_bytes(path);
    if (!bytes) {
        return nullptr;
    }

    const std::optional<std::vector<std::uint8_t>> normal =
        vfs.try_read_all_bytes(ModContent::relief_path(
            key.bank, key.record, ModContent::normal_suffix));
    const std::optional<std::vector<std::uint8_t>> rough =
        vfs.try_read_all_bytes(ModContent::relief_path(
            key.bank, key.record, ModContent::roughness_suffix));
    return decode(*bytes, normal, rough, key, detail);
}

/// Whether models/NAME stays inside the mount: a map layer's entity names are
/// the mod's own text ("../x" makes the VFS throw).
bool stays_inside(const std::string& name) {
    try {
        retroeng::vfs_path::normalize("models/" + name);
        return true;
    } catch (const std::invalid_argument&) {
        return false;
    }
}

std::shared_ptr<Mounted> snapshot_with_textures(
    const Mounted& from, DecodedTextures textures) {
    auto copy = std::make_shared<Mounted>();
    copy->files = from.files;
    copy->tables = from.tables;
    copy->enabled = from.enabled;
    copy->tables_from = from.tables_from;
    copy->has_textures = from.has_textures;
    copy->has_models = from.has_models;
    copy->models = from.models;
    copy->robots = from.robots;
    copy->textures = std::move(textures);
    return copy;
}

}  // namespace

std::vector<std::string> ModContent::enabled() { return now()->enabled; }

std::vector<std::string> ModContent::tables_from() {
    return now()->tables_from;
}

bool ModContent::has_textures() { return now()->has_textures; }

bool ModContent::has_models() { return now()->has_models; }

bool ModContent::has_tables() { return now()->tables != nullptr; }

Detail ModContent::detail() {
    std::lock_guard lock(state().gate);
    return state().detail;
}

void ModContent::use_detail(Detail detail) {
    {
        const std::lock_guard lock(state().gate);
        if (state().detail == detail) {
            return;
        }
        state().detail = detail;
    }

    // A change drops the decoded ones: made again at the new size on use.
    const std::shared_ptr<const Mounted> mounted = now();
    {
        const std::lock_guard lock(mounted->texture_gate);
        mounted->textures.clear();
    }
    retroeng::Log::info("Mods", std::string("HD textures at DETAIL ") +
                                    detail_name(detail) + ": 1/" +
                                    std::to_string(hd_detail::divisor(detail)) +
                                    " of each side");
}

std::shared_ptr<VirtualFileSystem> ModContent::files() {
    return now()->files;
}

void ModContent::mount(const std::string& mods_directory,
                       const std::vector<std::string>& names, bool tables,
                       const std::vector<retroeng::ModOverlay>& overlays) {
    const auto started = std::chrono::steady_clock::now();
    const std::vector<retroeng::ModEntry> found = scan_mods(mods_directory, {});

    // The mods asked for, in load order: one not found or not opening is
    // logged and skipped.
    std::vector<retroeng::ModEntry> wanted;
    for (const std::string& name : names) {
        const auto entry = std::find_if(
            found.begin(), found.end(), [&name](const retroeng::ModEntry& mod) {
                return retroeng::vfs_path::equals_ignore_case(mod.name, name);
            });
        if (entry == found.end()) {
            retroeng::Log::warn("Mods", "Mod '" + name +
                                            "' is not in the mods folder");
            continue;
        }
        if (!entry->mounts()) {
            retroeng::Log::warn("Mods", "Mod '" + entry->name +
                                            "' does not open (" +
                                            entry->problem.value_or("") +
                                            "); skipped");
            continue;
        }

        wanted.push_back(*entry);
    }

    // The unsaved edits on their mods; a mod of theirs missing (a save mod
    // not written yet) leaves them out rather than every mod.
    std::string error;
    std::shared_ptr<const retroeng::ModStack> stack = retroeng::ModStack::open(
        wanted, overlays, retroeng::ZipMode::InPlace, &error);
    if (!stack) {
        retroeng::Log::warn("Mods", "Unsaved edits not shown (" + error + ")");
        stack = retroeng::ModStack::open(wanted);
    }
    std::vector<std::string> mounted;
    for (const retroeng::ModEntry& mod : stack->mods()) {
        mounted.push_back(mod.name);
    }

    if (mounted.empty()) {
        mount(std::shared_ptr<VirtualFileSystem>{},
              std::vector<std::string>{}, tables);
        return;
    }

    // The files live as long as their stack.
    mount(std::shared_ptr<VirtualFileSystem>(stack, &stack->files()),
          std::move(mounted), tables);

    // The file lists and tables only: models and textures are read when a
    // map asks for them.
    const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - started);
    retroeng::Log::info("Mods", "Mounted in " +
                                    std::to_string(elapsed.count()) + " ms");
}

void ModContent::mount(std::shared_ptr<VirtualFileSystem> vfs,
                       std::optional<std::vector<std::string>> names,
                       bool tables) {
    const std::shared_ptr<const Mounted> was = now();
    const std::shared_ptr<VirtualFileSystem> old_files = was->files;
    const std::shared_ptr<VirtualFileSystem> old_tables = was->tables;

    std::vector<std::string> enabled;
    if (names) {
        enabled = std::move(*names);
    } else if (vfs) {
        // Highest priority first; the load order is the reverse.
        const std::vector<std::shared_ptr<retroeng::VfsMountInfo>> mounts =
            vfs->mounts();
        for (auto it = mounts.rbegin(); it != mounts.rend(); ++it) {
            enabled.push_back((*it)->name);
        }
    }

    const bool has_textures = vfs && !vfs->enumerate("textures/").empty();
    const bool has_models = vfs && !vfs->enumerate("models/").empty();

    std::vector<std::string> table_files;
    int robot_files = 0;
    if (vfs) {
        for (const std::string& path : vfs->enumerate("tables/")) {
            if (ends_with_json_lower(path)) {
                table_files.push_back(path);
            }
        }
        for (const std::string& path : vfs->enumerate("robots/")) {
            if (ends_with_json_lower(path)) {
                ++robot_files;
            }
        }
    }

    // The tables read through the same mods (the highest that has a table
    // wins); without one the shipped tables stay in effect untouched. Robot
    // files (robots/*.json) are table rows too.
    std::shared_ptr<VirtualFileSystem> tables_vfs;
    std::vector<std::string> tables_from;
    if (tables) {
        tables_vfs = (table_files.size() + static_cast<std::size_t>(robot_files) >
                      0)
                         ? vfs
                         : nullptr;
        tables_from = enabled;
    } else {
        tables_vfs = old_tables;
        tables_from = was->tables_from;
    }

    auto next = std::make_shared<Mounted>();
    next->files = vfs;
    next->tables = tables_vfs;
    next->enabled = enabled;
    next->tables_from = tables_from;
    next->has_textures = has_textures;
    next->has_models = has_models;
    {
        std::lock_guard lock(state().gate);
        state().mounted = next;
    }

    // The table stack is cached by the files it was made from; a new mount is
    // a new stack (the C# port compares references, the port's cache the
    // pointer and a version).
    Materials::invalidate();

    MapLayers::install(vfs.get());
    MapTerrains::install(vfs.get());
    ModMaps::install(vfs.get());
    missions::ModMissions::install(vfs);

    if (tables &&
        (tables_vfs != nullptr ||
         (old_tables != nullptr && data::GameTables::mods() == old_tables))) {
        data::GameTables::set_mods(tables_vfs);
    }

    // A file system goes when neither the textures and models nor the tables
    // read it any more (the shared_ptr drops it).

    if (vfs) {
        std::string message = "Mods " + join(enabled, ", ") + ": " +
                              (has_textures ? "textures" : "no textures") +
                              ", " + (has_models ? "models" : "no models") +
                              ", ";
        if (!tables) {
            message += "tables unchanged";
        } else if (!table_files.empty()) {
            std::vector<std::string> stems;
            stems.reserve(table_files.size());
            for (const std::string& path : table_files) {
                stems.push_back(stem_of(path));
            }
            message += "tables " + join(stems, ", ");
        } else {
            message += "no tables";
        }
        if (tables && robot_files > 0) {
            message += ", robots " + std::to_string(robot_files);
        }
        retroeng::Log::info("Mods", message);

        // Tables the game no longer reads (tables/ai.json: the removed smart
        // robots; tables/hazards.json: the removed burning fires, DOS fires
        // hurt nobody). A mod that has one still loads; the file is ignored,
        // said once per mount.
        static constexpr const char* retired[] = {"ai", "hazards"};
        for (const char* name : retired) {
            const bool present =
                std::any_of(table_files.begin(), table_files.end(),
                            [name](const std::string& path) {
                                return retroeng::vfs_path::equals_ignore_case(
                                    stem_of(path), name);
                            });
            if (present) {
                retroeng::Log::warn("Mods", data::GameTables::path_of(name) +
                                                " is no longer read; ignored");
            }
        }
    } else if (old_files) {
        retroeng::Log::info(
            "Mods", (tables || tables_vfs == nullptr)
                        ? "No mods"
                        : "No mods for textures and models; tables unchanged");
    }
}

void ModContent::unmount() {
    mount(std::shared_ptr<VirtualFileSystem>{}, std::vector<std::string>{},
          true);
}

std::string ModContent::texture_path(int bank, int record) {
    return "textures/TEXTURE." + three_digits(bank) + "/" +
           three_digits(record) + ".png";
}

void ModContent::prefetch(const std::vector<TextureKey>& wanted) {
    const std::shared_ptr<const Mounted> mounted = now();
    if (!mounted->files || !mounted->has_textures) {
        return;
    }

    const auto clock = std::chrono::steady_clock::now();
    DecodedTextures next;
    std::vector<TextureKey> todo;
    std::set<TextureKey> seen;
    {
        std::lock_guard lock(mounted->texture_gate);
        for (const TextureKey& key : wanted) {
            if (!seen.insert(key).second) {
                continue;
            }
            const auto kept = mounted->textures.find(key);
            if (kept != mounted->textures.end()) {
                next.emplace(key, kept->second);
            } else if (mounted->files->exists(
                           texture_path(key.bank, key.record))) {
                todo.push_back(key);
            }
        }
    }

    const std::size_t kept_count = next.size();
    const Detail detail = ModContent::detail();
    std::vector<std::shared_ptr<const HdTexture>> decoded(todo.size());
    if (!todo.empty()) {
        retroeng::JobSystem::shared().parallel_for(
            static_cast<int>(todo.size()), 1, [&](int i) {
                decoded[static_cast<std::size_t>(i)] =
                    load(*mounted->files,
                         todo[static_cast<std::size_t>(i)], detail);
            });
    }
    for (std::size_t i = 0; i < todo.size(); ++i) {
        next.emplace(todo[i], std::move(decoded[i]));
    }

    // Published only over the snapshot it was made for (a mount meanwhile has
    // its own, empty set).
    publish_if(mounted, snapshot_with_textures(*mounted, std::move(next)));
    if (!todo.empty()) {
        const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - clock);
        retroeng::Log::info(
            "Mods", std::to_string(todo.size()) + " HD textures decoded in " +
                        std::to_string(elapsed.count()) + " ms (" +
                        std::to_string(kept_count) + " kept)");
    }
}

std::shared_ptr<const HdTexture> ModContent::texture(int bank, int record,
                                                     bool opaque, int width) {
    const std::shared_ptr<const Mounted> mounted = now();
    if (!mounted->files || !mounted->has_textures) {
        return nullptr;
    }

    const TextureKey key{bank, record, opaque, width};
    {
        std::lock_guard lock(mounted->texture_gate);
        const auto found = mounted->textures.find(key);
        if (found != mounted->textures.end()) {
            return found->second;
        }
    }

    std::shared_ptr<const HdTexture> decoded =
        load(*mounted->files, key, detail());
    std::lock_guard lock(mounted->texture_gate);
    return mounted->textures.try_emplace(key, std::move(decoded))
        .first->second;
}

void ModContent::handed(int bank, int record, bool opaque) {
    Handed& handed = handed_state();
    const std::lock_guard lock(handed.gate);
    handed.keys.insert(TextureKey{bank, record, opaque});
}

void ModContent::trim_handed() {
    Handed& handed = handed_state();
    std::set<TextureKey> keys;
    {
        const std::lock_guard lock(handed.gate);
        keys.swap(handed.keys);
    }

    if (keys.empty()) {
        return;
    }

    const std::shared_ptr<const Mounted> mounted = now();
    if (!mounted->files) {
        return;
    }

    const std::lock_guard lock(mounted->texture_gate);
    for (const TextureKey& key : keys) {
        mounted->textures.erase(key);
    }
}

std::string ModContent::relief_path(int bank, int record,
                                    std::string_view suffix) {
    return "textures/TEXTURE." + three_digits(bank) + "/" +
           three_digits(record) + std::string(suffix) + ".png";
}

void ModContent::premultiply(formats::MutableByteSpan rgba, bool opaque) {
    mods::premultiply(rgba, opaque);
}

std::shared_ptr<const ModelReplacement> ModContent::model(
    const std::string& name) {
    const std::shared_ptr<const Mounted> mounted = now();
    if (!mounted->files || !mounted->has_models || name.empty() ||
        !stays_inside(name)) {
        return nullptr;
    }

    {
        std::lock_guard lock(mounted->models->gate);
        const auto found = mounted->models->values.find(name);
        if (found != mounted->models->values.end()) {
            return found->second;
        }
    }

    // A read on first use, timed for LoadHitches.
    const auto started = std::chrono::steady_clock::now();
    std::shared_ptr<const ModelReplacement> loaded =
        ModelReplacement::load(*mounted->files, name);
    retroeng::devtools::LoadHitches::since("glb read", started);
    std::lock_guard lock(mounted->models->gate);
    return mounted->models->values.try_emplace(name, std::move(loaded))
        .first->second;
}

std::shared_ptr<const RobotReplacement> ModContent::robot(
    const std::string& name) {
    const std::shared_ptr<const Mounted> mounted = now();
    if (!mounted->files || !mounted->has_models || name.empty() ||
        !stays_inside(name)) {
        return nullptr;
    }

    {
        std::lock_guard lock(mounted->robots->gate);
        const auto found = mounted->robots->values.find(name);
        if (found != mounted->robots->values.end()) {
            return found->second;
        }
    }

    const auto started = std::chrono::steady_clock::now();
    std::shared_ptr<const RobotReplacement> loaded =
        RobotReplacement::load(*mounted->files, name);
    retroeng::devtools::LoadHitches::since("robot glb read", started);
    std::lock_guard lock(mounted->robots->gate);
    return mounted->robots->values.try_emplace(name, std::move(loaded))
        .first->second;
}

}  // namespace skynet::mods
