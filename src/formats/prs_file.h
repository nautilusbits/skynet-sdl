#pragma once

// Port of SkyNet.Formats/PrsFile.cs: the INI-like .PRS text tables.

#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "formats/bytes.h"

namespace skynet::formats {

/// An INI-like .PRS text table: `key = value` lines with both sides stripped,
/// ';' comment lines and '[section]' lines skipped, lines without '=' (or
/// starting with it) ignored. The first definition of a key wins. Keys are
/// case-sensitive.
class PrsFile {
public:
    static PrsFile parse(ByteSpan bytes);

    /// Key -> value, first definition only.
    const std::unordered_map<std::string, std::string>& values() const {
        return values_;
    }

    /// Keys in first-definition order.
    const std::vector<std::string>& keys() const { return keys_; }

    std::string text(std::string_view key,
                     std::string_view fallback = {}) const;

private:
    std::unordered_map<std::string, std::string> values_;
    std::vector<std::string> keys_;
};

}  // namespace skynet::formats
