// Decimal text to double (see number_text.h).

#include "core/number_text.h"

#include <cerrno>
#include <cstdlib>
#include <string>

namespace skynet {

bool parse_double(const char* first, const char* last, double& out) {
    if (first == last) {
        return false;
    }

    // strtod needs a terminated string; the range may sit inside a longer one.
    const std::string text(first, last);
    char* end = nullptr;
    errno = 0;
    const double value = std::strtod(text.c_str(), &end);
    if (errno == ERANGE || end != text.c_str() + text.size()) {
        return false;
    }

    out = value;
    return true;
}

}  // namespace skynet
