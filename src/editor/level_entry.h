#pragma once

// One entry of a running session's map: the map and the session's
// maps_entered() count then. The same map entered again (an exit back, a
// restart) is another entry, so what was read or queued for the last one
// (Inspect's record index, a pending Fire trigger) is stale.

namespace skynet::editor {

struct LevelEntry {
    int map = 0;
    /// GameSession::maps_entered() at the entry; -1: none yet.
    int entered = -1;

    bool operator==(const LevelEntry& other) const {
        return map == other.map && entered == other.entered;
    }
    bool operator!=(const LevelEntry& other) const { return !(*this == other); }
};

}  // namespace skynet::editor
