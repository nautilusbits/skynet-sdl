#pragma once

// One baked input of a map block or ground layer (BlockInput.cs): a name
// (BakeInputs) and the MD5 of its bytes, "" when the data lacks it. The block's
// source hash is built from these, so a block baked against other inputs is
// stale.

#include <string>

namespace skynet::baking {

struct BlockInput {
    std::string name;
    std::string md5;

    bool operator==(const BlockInput& other) const {
        return name == other.name && md5 == other.md5;
    }
    bool operator!=(const BlockInput& other) const { return !(*this == other); }
};

}  // namespace skynet::baking
