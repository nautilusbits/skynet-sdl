#include "editor/trigger_text.h"

#include <cstdio>

namespace skynet::editor::trigger_text {

std::string hex2(int value) {
    char text[16];
    std::snprintf(text, sizeof(text), "0x%02X", value);
    return text;
}

std::string number(int value) {
    char text[32];
    std::snprintf(text, sizeof(text), "%d", value);
    return text;
}

}  // namespace skynet::editor::trigger_text
