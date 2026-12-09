#include "master/stdin_lines.h"

#include <mutex>
#include <thread>
#include <utility>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <unistd.h>
#endif

namespace skynet::master {

namespace {

constexpr std::size_t chunk_bytes = 1024;

/// One read from stdin; 0 at its end or on an error.
std::size_t read_some(char* buffer, std::size_t size) {
#if defined(_WIN32)
    DWORD got = 0;
    const HANDLE input = GetStdHandle(STD_INPUT_HANDLE);
    if (input == nullptr || input == INVALID_HANDLE_VALUE) {
        return 0;
    }
    if (!ReadFile(input, buffer, static_cast<DWORD>(size), &got, nullptr)) {
        return 0;
    }
    return got;
#else
    const ssize_t got = ::read(STDIN_FILENO, buffer, size);
    return got > 0 ? static_cast<std::size_t>(got) : 0;
#endif
}

}  // namespace

struct StdinLines::Shared {
    std::mutex mutex;
    std::vector<std::string> lines;
};

StdinLines::StdinLines() : shared_(std::make_shared<Shared>()) {
    // The thread shares the queue, which outlives this object if needed.
    std::thread reader([shared = shared_] {
        std::string pending;
        char buffer[chunk_bytes];
        for (;;) {
            const std::size_t got = read_some(buffer, sizeof buffer);
            if (got == 0) {
                return;
            }

            // Whole lines go to the queue; "\r\n" and "\n" both end one.
            pending.append(buffer, got);
            std::size_t end = 0;
            while ((end = pending.find('\n')) != std::string::npos) {
                std::string line = pending.substr(0, end);
                pending.erase(0, end + 1);
                if (!line.empty() && line.back() == '\r') {
                    line.pop_back();
                }
                std::lock_guard<std::mutex> lock(shared->mutex);
                shared->lines.push_back(std::move(line));
            }
        }
    });
    reader.detach();
}

std::vector<std::string> StdinLines::take() {
    std::vector<std::string> due;
    std::lock_guard<std::mutex> lock(shared_->mutex);
    due.swap(shared_->lines);
    return due;
}

}  // namespace skynet::master
