#include "storage/cache_version.h"

#include <array>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <system_error>

#include "retroeng/core/log.h"

namespace skynet::storage {

namespace {

namespace fs = std::filesystem;

constexpr const char* log_area = "Cache";

/// What the game makes again by itself, by the names its owners use:
/// IrradianceFiles, ReflectionFiles, NavCache, then BlockStore's folder and
/// stamp of each data set.
constexpr std::array<const char*, 7> generated = {
    "lighting", "reflections", "nav",         "skynet",
    "shock",    "skynet.stamp", "shock.stamp",
};

std::string read(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}

bool write(const fs::path& file, const std::string& text) {
    std::ofstream out(file, std::ios::binary | std::ios::trunc);
    out << text;
    out.close();
    return !out.fail();
}

CacheVersion::Result failed(const std::string& what) {
    retroeng::Log::warn(log_area, what + "; tried again at the next start");
    return CacheVersion::Result::Failed;
}

}  // namespace

CacheVersion::Result CacheVersion::refresh(const std::string& cache,
                                           const std::string& build) {
    const fs::path root = fs::u8path(cache);
    const fs::path file = root / file_name;
    const std::string last = read(file);
    if (last == build) {
        return Result::Current;
    }

    bool had_any = false;
    for (const char* name : generated) {
        std::error_code error;
        had_any |= fs::remove_all(root / name, error) > 0 && !error;
        if (error) {
            return failed(std::string("cache/") + name +
                          " of another build cannot be deleted (" +
                          error.message() + ")");
        }
    }

    // Named last: a clearing cut short starts again.
    std::error_code error;
    fs::create_directories(root, error);
    if (error || !write(file, build)) {
        return failed("The cache cannot be given this build's name");
    }

    if (had_any) {
        retroeng::Log::info(
            log_area, "Made by " + (last.empty() ? "an older build" : last) +
                          ": deleted, made again as needed");
    }
    return Result::Cleared;
}

}  // namespace skynet::storage
