#pragma once

// The game's tests are doctest's: each tests/<area>/<name>_tests.cpp holds one
// TEST_SUITE("<name>") of TEST_CASE("<name>: <what>")s, which register
// themselves; tests/support/main.cpp runs them. CTest runs each suite as
// skynet_tests.<name> (tests/CMakeLists.txt).
//
// CHECK_EQ binds its values by reference, but only for the one full
// expression of the check: a reference into a temporary, as `*optional()`
// hands back, lives as long as the comparison and its message need it.

#include <doctest/doctest.h>

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace skynet_tests {

/// A file in the build folder that is removed when the test ends.
class TempFile {
public:
    explicit TempFile(std::vector<std::uint8_t> bytes);
    ~TempFile();

    TempFile(const TempFile&) = delete;
    TempFile& operator=(const TempFile&) = delete;

    const std::string& path() const { return path_; }

private:
    std::string path_;
};

std::vector<std::uint8_t> read_file(const std::string& path);

/// A new, empty folder in the temp folder, unique per process and per call
/// (<temp>/<prefix>_<pid>_<n>): two test runs at once never share one.
std::filesystem::path unique_temp_dir(const std::string& prefix);

}  // namespace skynet_tests
