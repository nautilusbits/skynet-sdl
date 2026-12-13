#pragma once

// The Assets list's kept thumbnails by entry key, least recently drawn first
// out past a cap. One let go is retired, not dropped: this frame's draw list
// may still name its texture, so the owner frees it at the next frame's start.
//
//   begin_frame ─► take_retired (owner frees) ─► find / keep per row drawn

#include <algorithm>
#include <cstdint>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace skynet::editor {

template <typename T>
class ThumbCache {
public:
    explicit ThumbCache(int cap) : cap_(cap) {}

    /// The kept thumbnail of `key`, marked drawn; null when none is kept.
    T* find(const std::string& key) {
        auto found = kept_.find(key);
        if (found == kept_.end()) {
            return nullptr;
        }
        found->second.used = ++clock_;
        return &found->second.value;
    }

    /// Keeps `value` for `key`, marked drawn; past the cap the least recently
    /// drawn is retired, but none drawn this frame: large tiles on a wide
    /// panel show more than the cap, and retiring them would make them all
    /// again every frame.
    T& keep(const std::string& key, T value) {
        Kept& kept = kept_[key];
        kept.value = std::move(value);
        kept.used = ++clock_;
        while (static_cast<int>(kept_.size()) > cap_) {
            auto oldest = std::min_element(
                kept_.begin(), kept_.end(), [](const auto& a, const auto& b) {
                    return a.second.used < b.second.used;
                });
            if (oldest->second.used > frame_start_) {
                break;
            }

            retired_.push_back(std::move(oldest->second.value));
            kept_.erase(oldest);
        }
        return kept_[key].value;
    }

    /// A new frame starts: what this frame draws is not retired by it.
    void begin_frame() { frame_start_ = clock_; }

    /// The thumbnails let go, for the owner to free.
    std::vector<T> take_retired() { return std::exchange(retired_, {}); }

    /// Retires every kept thumbnail.
    void clear() {
        for (auto& [key, kept] : kept_) {
            (void)key;
            retired_.push_back(std::move(kept.value));
        }
        kept_.clear();
    }

    int size() const { return static_cast<int>(kept_.size()); }

private:
    struct Kept {
        T value;
        std::uint64_t used = 0;
    };

    int cap_;
    std::map<std::string, Kept> kept_;
    std::vector<T> retired_;
    std::uint64_t clock_ = 0;
    std::uint64_t frame_start_ = 0;
};

}  // namespace skynet::editor
