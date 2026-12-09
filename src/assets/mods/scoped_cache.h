#pragma once

// Port of SkyNet.Game/Mods/ScopedCache.cs: GPU objects a map's renderer scope
// owns, by key: built on first use, forgotten when the map's scope is released
// (release()), so a drawer that outlives the map (the drops' models, the
// cockpit) builds them again instead of drawing destroyed handles.
//
//   cache.get(model, Build)   // MAP.210: built
//   cache.release()           // MAP.210's scope released
//   cache.get(model, Build)   // MAP.211: built again

#include <map>
#include <utility>

namespace skynet::mods {

template <typename Key, typename Value>
class ScopedCache {
public:
    /// `key`'s object, built by `build(key)` when not yet made in this scope.
    template <typename Build>
    Value& get(const Key& key, Build build) {
        auto found = items_.find(key);
        if (found != items_.end()) {
            return found->second;
        }

        return items_.emplace(key, build(key)).first->second;
    }

    /// Whether `key`'s object is built in this scope.
    bool contains(const Key& key) const { return items_.count(key) != 0; }

    /// What was built since the last release.
    const std::map<Key, Value>& values() const { return items_; }

    /// The map's scope went: everything is built again on its next use.
    void release() { items_.clear(); }

private:
    std::map<Key, Value> items_;
};

}  // namespace skynet::mods
