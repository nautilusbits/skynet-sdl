#include "support/test_support.h"

#include <atomic>
#include <cstdio>
#include <random>
#include <system_error>

#if defined(_WIN32)
#include <process.h>
#else
#include <unistd.h>
#endif

#include "retroeng/core/file_io.h"

namespace skynet_tests {

namespace {
std::atomic<int> counter{0};

int process_id() {
#if defined(_WIN32)
    return _getpid();
#else
    return static_cast<int>(getpid());
#endif
}
}

TempFile::TempFile(std::vector<std::uint8_t> bytes) {
    const int id = counter.fetch_add(1);
    char name[64];
    std::snprintf(name, sizeof(name), "skynet_test_%d_%d.tmp",
                  static_cast<int>(std::random_device{}() & 0x7fffffff), id);
    path_ = name;
    retroeng::FileWriter writer(path_);
    if (!bytes.empty()) {
        writer.write(bytes.data(), bytes.size());
    }
    writer.close();
}

TempFile::~TempFile() {
    std::remove(path_.c_str());
}

std::filesystem::path unique_temp_dir(const std::string& prefix) {
    const std::filesystem::path temp = std::filesystem::temp_directory_path();
    const std::string stem = prefix + "_" + std::to_string(process_id()) + "_";

    // create_directory is false when the folder exists (a crashed run's
    // leftover with a recycled pid): take the next number.
    for (;;) {
        const std::filesystem::path path =
            temp / (stem + std::to_string(counter.fetch_add(1)));
        std::error_code error;
        if (std::filesystem::create_directory(path, error)) {
            return path;
        }
        if (error) {
            throw std::filesystem::filesystem_error("unique_temp_dir", path,
                                                    error);
        }
    }
}

std::vector<std::uint8_t> read_file(const std::string& path) {
    const auto handle = retroeng::FileHandle::open_read(path);
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(handle->size()));
    if (!bytes.empty()) {
        handle->read_at(0, bytes.data(), bytes.size());
    }
    return bytes;
}

}  // namespace skynet_tests
