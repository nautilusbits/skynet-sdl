#pragma once

// Text helpers the MCP tools share.

#include <string>
#include <string_view>
#include <vector>

namespace skynet::editor::mcp_text {

std::string lower_ascii(std::string text);

/// Equal, case ignored.
bool iequals(std::string_view a, std::string_view b);

/// `needle` in `haystack`, case ignored.
bool contains_ci(std::string_view haystack, std::string_view needle);

std::string trimmed(std::string text);

std::string joined(const std::vector<std::string>& words,
                   std::string_view separator);

/// "007".
std::string pad3(int value);

}  // namespace skynet::editor::mcp_text
