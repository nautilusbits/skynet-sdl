#include "assets/mods/sprite_models.h"

#include <algorithm>
#include <cmath>
#include <chrono>
#include <cstdint>
#include <limits>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

#include "retroeng/core/animated_model.h"
#include "retroeng/core/gltf.h"
#include "retroeng/core/load_hitches.h"
#include "retroeng/core/log.h"
#include "retroeng/core/vfs_path.h"
#include "retroeng/core/virtual_file_system.h"
#include "data/game_tables.h"
#include "assets/mods/mod_content.h"
#include "assets/mods/model_replacement.h"

namespace skynet::mods {

namespace {

using retroeng::VirtualFileSystem;

constexpr int record_bits = 7;
constexpr int max_record = 0x7F;
constexpr int max_bank = 999;

/// int.TryParse (digits only): no sign, no whitespace, fits an int.
bool parse_digits(std::string_view text, int& value) {
    if (text.empty()) {
        return false;
    }
    long long result = 0;
    for (const char c : text) {
        if (c < '0' || c > '9') {
            return false;
        }
        result = result * 10 + (c - '0');
        if (result > std::numeric_limits<int>::max()) {
            return false;
        }
    }
    value = static_cast<int>(result);
    return true;
}

/// C#'s D3: three digits, zero padded.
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

/// Path.GetExtension: from the last dot after the last separator; empty when
/// there is none (or the dot ends the name).
std::string extension_of(std::string_view name) {
    const std::size_t dot = name.find_last_of('.');
    if (dot == std::string_view::npos || dot + 1 == name.size()) {
        return {};
    }
    return std::string(name.substr(dot));
}

bool is_extension(std::string_view extension) {
    return retroeng::vfs_path::equals_ignore_case(extension, ".glb") ||
           retroeng::vfs_path::equals_ignore_case(extension, ".gltf");
}

/// An animated sprite model's levels of detail: NAME.lodN.glb up to the first
/// missing (one that does not read is logged and ends the list).
std::vector<std::shared_ptr<const retroeng::AnimatedModel>> animated_levels(
    VirtualFileSystem& files, const std::string& name,
    const std::string& main) {
    std::vector<std::shared_ptr<const retroeng::AnimatedModel>> levels;
    for (int level = 1; level <= LodSettings::max_levels; ++level) {
        const std::string path =
            std::string(SpriteModels::folder) +
            LodSettings::file_name(name, level) + ".glb";
        if (!LodSettings::same_mod(files, main, path)) {
            break;
        }
        const std::optional<std::vector<std::uint8_t>> bytes =
            files.try_read_all_bytes(path);
        if (!bytes) {
            break;
        }

        try {
            levels.push_back(std::make_shared<const retroeng::AnimatedModel>(
                retroeng::Gltf::load_animated(
                    *bytes, [&files](const std::string& uri)
                                -> std::optional<std::vector<std::uint8_t>> {
                        return files.try_read_all_bytes(
                            std::string(SpriteModels::folder) + uri);
                    })));
        } catch (const std::exception& e) {
            retroeng::Log::warn("Mods", path + ": " + e.what() +
                                            "; levels from here not drawn");
            break;
        }
    }
    return levels;
}

/// What was loaded, and the snapshots it was made from (read from any
/// thread).
struct Loaded {
    std::shared_ptr<VirtualFileSystem> tables;
    std::shared_ptr<VirtualFileSystem> files;
    std::map<int, std::shared_ptr<const SpriteModel>> models;
};

}  // namespace

std::shared_ptr<const std::map<int, std::shared_ptr<const SpriteModel>>>
SpriteModels::current() {
    const std::shared_ptr<VirtualFileSystem> tables = data::GameTables::mods();
    const std::shared_ptr<VirtualFileSystem> files = ModContent::files();

    static std::mutex gate;
    static std::shared_ptr<const Loaded> loaded;
    {
        std::lock_guard lock(gate);
        if (loaded && loaded->tables == tables && loaded->files == files) {
            return {loaded, &loaded->models};
        }
    }

    auto next = std::make_shared<Loaded>();
    next->tables = tables;
    next->files = files;
    next->models = SpriteModels::load(tables.get(), files.get());

    {
        std::lock_guard lock(gate);
        loaded = std::move(next);
        return {loaded, &loaded->models};
    }
}

retroeng::Mat4 SpriteModel::world(retroeng::Vec3 foot, float height,
                                  float seconds, int seed) const {
    constexpr float degrees = 3.14159265358979323846f / 180.0f;
    constexpr float tau = 3.14159265358979323846f * 2.0f;

    const float size = box_max.y - box_min.y;
    const auto row_scale = static_cast<float>(row.scale);
    const float scale =
        row_scale > 0.0f
            ? row_scale
            : (size > 1e-6f ? height / size : 1.0f);

    const auto bits = static_cast<std::uint32_t>(seed);
    const std::uint32_t mixed = bits * 2654435761u;
    const float phase =
        static_cast<float>(mixed) /
        static_cast<float>(std::numeric_limits<std::uint32_t>::max());

    const auto row_yaw = static_cast<float>(row.yaw);
    const auto row_spin = static_cast<float>(row.spin);
    const auto row_bob = static_cast<float>(row.bob);
    const auto row_offset_y = static_cast<float>(row.offset_y);

    const float yaw = row_yaw + row_spin * seconds +
                      (row_spin != 0.0f ? phase * 360.0f : 0.0f);
    const float lift =
        row_offset_y +
        row_bob * std::sin(tau * (seconds * SpriteModel::bob_rate + phase));
    const retroeng::Vec3 bottom{(box_min.x + box_max.x) / 2.0f, box_min.y,
                                (box_min.z + box_max.z) / 2.0f};

    return retroeng::Mat4::create_translation(-bottom) *
           retroeng::Mat4::create_scale(scale) *
           retroeng::Mat4::create_rotation_y(yaw * degrees) *
           retroeng::Mat4::create_translation(
               foot + retroeng::Vec3{0.0f, lift, 0.0f});
}

retroeng::Mat4 SpriteModel::tumbled(retroeng::Vec3 centre, float height,
                                    retroeng::Vec3 velocity,
                                    float angle) const {
    constexpr float degrees = 3.14159265358979323846f / 180.0f;
    constexpr float tiny = 1e-6f;

    const float size = box_max.y - box_min.y;
    const auto row_scale = static_cast<float>(row.scale);
    const float scale =
        row_scale > 0.0f ? row_scale : (size > tiny ? height / size : 1.0f);

    // The roll axis: up x the level flight (a straight drop rolls about X).
    const retroeng::Vec3 level{velocity.x, 0.0f, velocity.z};
    const retroeng::Vec3 axis =
        level.length_squared() > tiny
            ? retroeng::normalize(
                  retroeng::cross(retroeng::Vec3{0.0f, 1.0f, 0.0f}, level))
            : retroeng::Vec3{1.0f, 0.0f, 0.0f};

    return retroeng::Mat4::create_translation(-((box_min + box_max) / 2.0f)) *
           retroeng::Mat4::create_scale(scale) *
           retroeng::Mat4::create_rotation_y(static_cast<float>(row.yaw) *
                                             degrees) *
           retroeng::Mat4::create_from_quaternion(
               retroeng::create_from_axis_angle(axis, angle)) *
           retroeng::Mat4::create_translation(centre);
}

data::TableFile<std::vector<data::SpriteModelRow>> SpriteModels::base() {
    data::TableFile<std::vector<data::SpriteModelRow>> table;
    table.table = data::table_names::sprite_models;
    table.address = "";
    table.source = "mod rule";
    table.source_md5 = "";
    table.tool = "SpriteModels";
    return table;
}

std::vector<data::SpriteModelRow> SpriteModels::rows(
    retroeng::VirtualFileSystem* mods) {
    return data::GameTables::layer(data::table_names::sprite_models,
                                   data::table_schemas::sprite_models(), base(),
                                   mods)
        .rows;
}

bool SpriteModels::try_key(std::string_view text, int& sprite) {
    sprite = 0;
    const std::size_t slash = text.find('/');
    if (slash == std::string_view::npos ||
        text.find('/', slash + 1) != std::string_view::npos) {
        return false;
    }

    int bank = 0;
    int record = 0;
    if (!parse_digits(text.substr(0, slash), bank) || bank > max_bank ||
        !parse_digits(text.substr(slash + 1), record) ||
        record > max_record) {
        return false;
    }

    sprite = (bank << record_bits) | record;
    return true;
}

std::string SpriteModels::key_of(int sprite) {
    return three_digits(sprite >> record_bits) + "/" +
           three_digits(sprite & max_record);
}

std::shared_ptr<const SpriteModel> SpriteModels::drawn(int sprite, Look look) {
    if (look != Look::Enhanced) {
        return nullptr;
    }

    const auto models = current();
    const auto found = models->find(sprite);
    return found == models->end() ? nullptr : found->second;
}

std::map<int, std::shared_ptr<const SpriteModel>> SpriteModels::load(
    VirtualFileSystem* tables, VirtualFileSystem* files) {
    const auto started = std::chrono::steady_clock::now();
    std::map<int, std::shared_ptr<const SpriteModel>> models;
    if (tables == nullptr || files == nullptr) {
        return models;
    }

    std::vector<data::SpriteModelRow> table_rows;
    try {
        table_rows = rows(tables);
    } catch (const std::exception& e) {
        retroeng::Log::warn("Mods",
                            std::string(e.what()) + "; sprites stay billboards");
        return models;
    }

    for (const data::SpriteModelRow& row : table_rows) {
        int sprite = 0;
        if (!try_key(row.sprite, sprite)) {
            retroeng::Log::warn(
                "Mods", "Table " +
                            std::string(data::table_names::sprite_models) +
                            ": sprite \"" + row.sprite +
                            "\" is not BANK/RECORD; skipped");
            continue;
        }

        if (std::shared_ptr<const SpriteModel> model = read(*files, sprite, row)) {
            models.emplace(sprite, std::move(model));
        }
    }

    if (!models.empty()) {
        retroeng::Log::info(
            "Mods", std::to_string(models.size()) +
                        " sprites drawn as models in the enhanced look");
    }

    retroeng::devtools::LoadHitches::since("sprite models read", started);
    return models;
}

std::shared_ptr<const SpriteModel> SpriteModels::read(
    VirtualFileSystem& files, int sprite, const data::SpriteModelRow& row) {
    const std::string& name = row.model;
    const std::string extension = extension_of(name);
    const std::string path = std::string(folder) + name;
    const std::optional<std::vector<std::uint8_t>> bytes =
        (name.find_first_of("/\\") == std::string::npos &&
         is_extension(extension))
            ? files.try_read_all_bytes(path)
            : std::nullopt;
    if (!bytes) {
        retroeng::Log::warn(
            "Mods", "Table " +
                        std::string(data::table_names::sprite_models) + ": " +
                        row.sprite + ": no model " + path +
                        " (a .glb in the mod's " + folder + "); skipped");
        return nullptr;
    }

    try {
        retroeng::AnimatedModel animated = retroeng::Gltf::load_animated(
            *bytes, [&files](const std::string& uri)
                        -> std::optional<std::vector<std::uint8_t>> {
                return files.try_read_all_bytes(std::string(folder) + uri);
            });
        if (!animated.clips().empty()) {
            auto model = std::make_shared<SpriteModel>();
            model->sprite = sprite;
            model->row = row;
            const std::string stem =
                name.substr(0, name.size() - extension.size());
            const std::pair<retroeng::Vec3, retroeng::Vec3> box =
                rest_box(animated);
            model->box_min = box.first;
            model->box_max = box.second;
            model->surfaces.reserve(animated.materials().size());
            for (const retroeng::GltfMaterial& material :
                 animated.materials()) {
                model->surfaces.push_back(
                    ReplacementSurface::build(path, animated.images(), material));
            }
            model->animated =
                std::make_shared<const retroeng::AnimatedModel>(
                    std::move(animated));
            // Its levels of detail, merged onto its own skeleton.
            const std::vector<std::shared_ptr<const retroeng::AnimatedModel>>
                levels = animated_levels(files, stem, path);
            std::vector<const retroeng::AnimatedModel*> level_models;
            level_models.reserve(levels.size());
            for (const std::shared_ptr<const retroeng::AnimatedModel>& level :
                 levels) {
                level_models.push_back(level.get());
            }
            model->lods = AnimatedLods::merge(model->animated, level_models,
                                              LodSettings::defaults(), path);
            return model;
        }
    } catch (const std::exception& e) {
        // Read as a static model below, which says what is wrong if that fails
        // too.
        retroeng::Log::info("Mods", path + ": not read as animated (" +
                                        e.what() + ")");
    }

    const std::string stem = name.substr(0, name.size() - extension.size());
    // `folder` below models/, as ModelReplacement::load names it.
    const std::shared_ptr<const ModelReplacement> replacement =
        ModelReplacement::load(files, std::string("sprites/") + stem);
    if (!replacement) {
        return nullptr;
    }

    retroeng::Vec3 min{std::numeric_limits<float>::max(),
                       std::numeric_limits<float>::max(),
                       std::numeric_limits<float>::max()};
    retroeng::Vec3 max{std::numeric_limits<float>::lowest(),
                       std::numeric_limits<float>::lowest(),
                       std::numeric_limits<float>::lowest()};
    bool any = false;
    for (const retroeng::GltfPrimitive& primitive :
         replacement->model.primitives) {
        for (const retroeng::Vec3& position : primitive.positions) {
            min = retroeng::min(min, position);
            max = retroeng::max(max, position);
            any = true;
        }
    }
    if (!any) {
        min = retroeng::Vec3{0.0f, 0.0f, 0.0f};
        max = retroeng::Vec3{0.0f, 0.0f, 0.0f};
    }

    auto model = std::make_shared<SpriteModel>();
    model->sprite = sprite;
    model->row = row;
    model->static_model = replacement;
    model->box_min = min;
    model->box_max = max;
    return model;
}

std::pair<retroeng::Vec3, retroeng::Vec3> SpriteModels::rest_box(
    const retroeng::AnimatedModel& model) {
    retroeng::AnimatedInstance rest(model);
    retroeng::Vec3 min{std::numeric_limits<float>::max(),
                       std::numeric_limits<float>::max(),
                       std::numeric_limits<float>::max()};
    retroeng::Vec3 max{std::numeric_limits<float>::lowest(),
                       std::numeric_limits<float>::lowest(),
                       std::numeric_limits<float>::lowest()};
    for (int p = 0; p < static_cast<int>(model.parts().size()); ++p) {
        const retroeng::AnimatedPart& part =
            model.parts()[static_cast<std::size_t>(p)];
        const std::vector<retroeng::Vec3> empty;
        const std::vector<retroeng::Vec3>& positions =
            part.shapes.empty() ? empty : part.shapes[0].positions;
        const std::pair<int, int> joints = model.joints_of(p);
        for (int j = joints.first; j < joints.first + joints.second; ++j) {
            const retroeng::Mat4& joint =
                rest.joints()[static_cast<std::size_t>(j)];
            for (const retroeng::Vec3& position : positions) {
                const retroeng::Vec3 placed =
                    retroeng::transform(position, joint);
                min = retroeng::min(min, placed);
                max = retroeng::max(max, placed);
            }
        }
    }

    return min.x <= max.x ? std::pair<retroeng::Vec3, retroeng::Vec3>{min, max}
                          : std::pair<retroeng::Vec3, retroeng::Vec3>{
                                retroeng::Vec3{0.0f, 0.0f, 0.0f},
                                retroeng::Vec3{0.0f, 0.0f, 0.0f}};
}

}  // namespace skynet::mods
