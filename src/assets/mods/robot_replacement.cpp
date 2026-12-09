#include "assets/mods/robot_replacement.h"

#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "retroeng/core/gltf.h"
#include "retroeng/core/log.h"
#include "retroeng/core/virtual_file_system.h"
#include "formats/bytes.h"

namespace skynet::mods {

namespace {

/// The template's levels of detail: models/NAME.robot.lodN.glb up to the first
/// missing (one that does not read is logged and ends the list).
std::vector<std::shared_ptr<const retroeng::AnimatedModel>> load_levels(
    retroeng::VirtualFileSystem& vfs, const std::string& name) {
    std::vector<std::shared_ptr<const retroeng::AnimatedModel>> levels;
    for (int level = 1; level <= LodSettings::max_levels; ++level) {
        const std::string path = "models/" + LodSettings::file_name(
                                                 name + RobotReplacement::suffix,
                                                 level) +
                                 ".glb";
        if (!LodSettings::same_mod(
                vfs, "models/" + name + RobotReplacement::suffix + ".glb",
                path)) {
            break;
        }
        std::optional<std::vector<std::uint8_t>> bytes =
            vfs.try_read_all_bytes(path);
        if (!bytes) {
            break;
        }

        try {
            levels.push_back(std::make_shared<const retroeng::AnimatedModel>(
                retroeng::Gltf::load_animated(*bytes)));
            retroeng::Log::info(
                "Mods", path + ": " +
                            std::to_string(levels.back()->parts().size()) +
                            " parts");
        } catch (const std::exception& e) {
            retroeng::Log::warn("Mods", path + ": " + e.what() +
                                            "; levels from here not drawn");
            break;
        }
    }

    return levels;
}

/// The template's models/NAME.robot.json (only "lod"); none or broken: the
/// defaults.
LodSettings lod_of(retroeng::VirtualFileSystem& vfs, const std::string& name) {
    const std::string path =
        "models/" + name + RobotReplacement::suffix + ".json";
    std::optional<std::vector<std::uint8_t>> json =
        vfs.try_read_all_bytes(path);
    if (!json) {
        return LodSettings::defaults();
    }

    try {
        return LodSettings::parse_file(std::string_view(
            reinterpret_cast<const char*>(json->data()), json->size()));
    } catch (const std::exception& e) {
        retroeng::Log::warn("Mods", path + ": " + e.what() +
                                        "; default levels of detail");
        return LodSettings::defaults();
    }
}

}  // namespace

RobotReplacement::RobotReplacement(AnimatedLods lods_)
    : lods(std::move(lods_)) {}

std::shared_ptr<RobotReplacement> RobotReplacement::load(
    retroeng::VirtualFileSystem& vfs, const std::string& name) {
    const std::string path = "models/" + name + suffix + ".glb";
    std::optional<std::vector<std::uint8_t>> bytes =
        vfs.try_read_all_bytes(path);
    if (!bytes) {
        return nullptr;
    }

    try {
        const std::shared_ptr<const retroeng::AnimatedModel> main =
            std::make_shared<const retroeng::AnimatedModel>(
                retroeng::Gltf::load_animated(*bytes));
        std::vector<ReplacementSurface> surfaces;
        surfaces.reserve(main->materials().size());
        for (const retroeng::GltfMaterial& material : main->materials()) {
            surfaces.push_back(
                ReplacementSurface::build(path, main->images(), material));
        }
        retroeng::Log::info("Mods", path + ": " +
                                        std::to_string(main->nodes().size()) +
                                        " nodes, " +
                                        std::to_string(main->parts().size()) +
                                        " parts, " +
                                        std::to_string(main->clips().size()) +
                                        " clips");

        // The levels of detail, merged onto the template's own skeleton.
        const std::vector<std::shared_ptr<const retroeng::AnimatedModel>>
            levels = load_levels(vfs, name);
        std::vector<const retroeng::AnimatedModel*> level_models;
        level_models.reserve(levels.size());
        for (const std::shared_ptr<const retroeng::AnimatedModel>& level :
             levels) {
            level_models.push_back(level.get());
        }

        auto replacement = std::make_shared<RobotReplacement>(
            AnimatedLods::merge(main, level_models, lod_of(vfs, name), path));
        replacement->path = path;
        replacement->surfaces = std::move(surfaces);
        return replacement;
    } catch (const std::exception& e) {
        // A broken file leaves the DOS robot in place; the game goes on.
        retroeng::Log::warn("Mods", path + ": " + e.what() +
                                        "; the DOS robot stays");
        return nullptr;
    }
}

}  // namespace skynet::mods
