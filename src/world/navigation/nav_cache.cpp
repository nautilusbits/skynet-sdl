// Port of SkyNet.Game/Navigation/NavCache.cs: a bake kept, and the check that
// it is still the right one (see nav_cache.h).

#include "world/navigation/nav_cache.h"

#include <chrono>
#include <exception>
#include <string>

#include "retroeng/core/file_io.h"
#include "retroeng/core/log.h"
#include "world/navigation/nav_mesh.h"

namespace skynet::navigation {

namespace {

constexpr const char* folder = "nav";
constexpr const char* extension = ".nav";

}  // namespace

std::string NavCache::path_of(const std::string& cache_folder,
                              const std::string& name) {
    return retroeng::path_join(
        retroeng::path_join(cache_folder, folder), name + extension);
}

std::shared_ptr<NavMesh> NavCache::get(
    const std::string& name, const retroeng::physics::CollisionWorld& world,
    const NavAgent& agent, const NavBuild& cells,
    const std::string& cache_folder) {
    const std::string path =
        cache_folder.empty() ? std::string() : path_of(cache_folder, name);

    if (!path.empty() && retroeng::file_exists(path)) {
        try {
            const std::shared_ptr<NavMesh> cached = NavMesh::load(path);
            if (cached && cached->is_for(world, agent, cells)) {
                retroeng::Log::info("Nav", name + " from " +
                                               retroeng::path_file_name(path));
                return cached;
            }
        } catch (const std::exception& e) {
            retroeng::Log::warn("Nav", retroeng::path_file_name(path) +
                                           " unreadable (" + e.what() +
                                           "): baked again");
        }
    }

    const auto started = std::chrono::steady_clock::now();
    std::shared_ptr<NavMesh> mesh = NavMesh::build(world, agent, cells);
    const long long ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                             std::chrono::steady_clock::now() - started)
                             .count();
    retroeng::Log::info("Nav", (name.empty() ? std::string("mesh") : name) +
                                   " baked in " + std::to_string(ms) + " ms");
    if (!path.empty() && mesh) {
        if (!mesh->save(path)) {
            retroeng::Log::warn("Nav", retroeng::path_file_name(path) +
                                           " not saved");
        }
    }

    return mesh;
}

}  // namespace skynet::navigation
