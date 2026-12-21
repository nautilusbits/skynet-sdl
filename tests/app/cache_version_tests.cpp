// The cache of another build is deleted, the player's files in it kept (#112).

#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

#include "storage/cache_version.h"
#include "support/test_support.h"

namespace skynet_tests {
namespace {

namespace fs = std::filesystem;
using skynet::storage::CacheVersion;
using Result = skynet::storage::CacheVersion::Result;

constexpr const char* generated[] = {
    "lighting/skynet/MAP.210/0123.reiv",
    "reflections/skynet/cfbd-v1/3f9a/MAP.231.reprobes",
    "nav/skynet-MAP.235-big.nav",
    "skynet/maps/MAP.210.block",
    "shock/maps/MAP.010.block",
    "skynet.stamp",
    "shock.stamp",
};

constexpr const char* kept[] = {
    "autosave/mission1/MAP.210.json",
    "datahash.txt",
    "notes.txt",
};

/// A cache folder with every kind of file, removed when the test ends.
class Cache {
public:
    Cache() : root_(unique_temp_dir("skynet-cache-version")) { fill(); }
    ~Cache() {
        std::error_code error;
        fs::remove_all(root_, error);
    }

    Cache(const Cache&) = delete;
    Cache& operator=(const Cache&) = delete;

    void fill() const {
        for (const char* file : generated) {
            write(file);
        }
        for (const char* file : kept) {
            write(file);
        }
    }

    Result refresh(const std::string& build) const {
        return CacheVersion::refresh(root_.u8string(), build);
    }

    bool has(const char* file) const { return fs::exists(root_ / file); }

    void check_generated(bool there) const {
        for (const char* file : generated) {
            CAPTURE(file);
            CHECK_EQ(there, has(file));
        }
    }

    void check_kept() const {
        for (const char* file : kept) {
            CAPTURE(file);
            CHECK(has(file));
        }
    }

    const fs::path& root() const { return root_; }

private:
    void write(const char* file) const {
        const fs::path full = root_ / file;
        fs::create_directories(full.parent_path());
        std::ofstream(full, std::ios::binary) << "x";
    }

    fs::path root_;
};

}  // namespace

TEST_SUITE("cache_version") {

TEST_CASE("A cache without a build's name is an older release's") {
    const Cache cache;
    CHECK(cache.refresh("2.0.10+aaaa") == Result::Cleared);
    cache.check_generated(false);
    cache.check_kept();
}

TEST_CASE("The same build keeps its cache") {
    const Cache cache;
    cache.refresh("2.0.10+aaaa");
    cache.fill();
    CHECK(cache.refresh("2.0.10+aaaa") == Result::Current);
    cache.check_generated(true);
}

TEST_CASE("Another commit of one version, newer or older, starts afresh") {
    const Cache cache;
    cache.refresh("2.0.10+aaaa");
    for (const char* build : {"2.0.10+bbbb", "2.0.9+cccc", "2.0.10"}) {
        CAPTURE(build);
        cache.fill();
        CHECK(cache.refresh(build) == Result::Cleared);
        cache.check_generated(false);
        cache.check_kept();
    }
}

TEST_CASE("A first start names its empty cache") {
    const Cache cache;
    const std::string fresh = (cache.root() / "new" / "cache").u8string();
    CHECK(CacheVersion::refresh(fresh, "2.0.10") == Result::Cleared);
    CHECK(CacheVersion::refresh(fresh, "2.0.10") == Result::Current);
}

TEST_CASE("A cache that cannot be named is no error") {
    // A file where the cache folder should be.
    const Cache cache;
    const std::string file = (cache.root() / "notes.txt").u8string();
    CHECK(CacheVersion::refresh(file, "2.0.10") == Result::Failed);
    CHECK(cache.has("notes.txt"));
}

}  // TEST_SUITE

}  // namespace skynet_tests
