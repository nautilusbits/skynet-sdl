#pragma once

// The menus' dictionaries key names case-insensitively: action names, key
// names and file names match in any case, as C#'s StringComparer.OrdinalIgnoreCase.

#include <algorithm>
#include <string>

namespace skynet {

struct CaseInsensitiveLess {
    bool operator()(const std::string& a, const std::string& b) const {
        return std::lexicographical_compare(
            a.begin(), a.end(), b.begin(), b.end(),
            [](char x, char y) {
                return lower(x) < lower(y);
            });
    }

private:
    static char lower(char c) {
        return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
    }
};

}  // namespace skynet
