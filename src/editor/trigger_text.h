#pragma once

// Numbers as the trigger graph's texts spell them.

#include <string>

namespace skynet::editor::trigger_text {

/// "0xF0".
std::string hex2(int value);

std::string number(int value);

}  // namespace skynet::editor::trigger_text
