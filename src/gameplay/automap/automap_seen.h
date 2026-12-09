#pragma once

// Port of SkyNet.Game/Automap/AutomapSeen.cs: what the automap may show, the
// current map's records the player has seen, by file offset. Wiped on a map
// change and by the clear cheat; kept in a save (format 9).

#include <algorithm>
#include <cstddef>
#include <unordered_set>
#include <vector>

namespace skynet::automap {

class AutomapSeen {
public:
    int count() const { return static_cast<int>(offsets_.size()); }

    bool contains(int offset) const { return offsets_.count(offset) != 0; }

    /// Marks a record seen; true when it was not before.
    bool mark(int offset) { return offsets_.insert(offset).second; }

    void clear() { offsets_.clear(); }

    /// The offsets, sorted (a save's list: the same game saves to the same
    /// bytes).
    std::vector<int> save() const {
        std::vector<int> out(offsets_.begin(), offsets_.end());
        std::sort(out.begin(), out.end());
        return out;
    }

    /// A save's list in place of what is marked.
    void restore(const std::vector<int>& offsets) {
        offsets_.clear();
        offsets_.insert(offsets.begin(), offsets.end());
    }

    bool empty() const { return offsets_.empty(); }

private:
    std::unordered_set<int> offsets_;
};

}  // namespace skynet::automap
