#pragma once

// Port of SkyNet.Edit/McpArgs.cs: a typed MCP tool's argument (name, JSON
// Schema type and what it means), input schemas built from lists of them, and
// the arguments read back. A wrong type or a missing required one throws
// retroeng::JsonDataException, which the tool answers as an error.
//
// "integer[]" is an array of integers, "string[]" of strings.

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "retroeng/core/json.h"

namespace skynet::editor {

struct McpArg {
    std::string name;
    std::string type;
    std::string description;
    bool required = false;
};

namespace mcp_args {

/// The JSON Schema object of `args`, e.g.
/// {"type":"object","properties":{"key":{"type":"integer"}}}.
std::string schema(const std::vector<McpArg>& args);

int integer(const retroeng::JsonItem& a, std::string_view name);
std::optional<int> opt_int(const retroeng::JsonItem& a, std::string_view name);
std::optional<float> opt_float(const retroeng::JsonItem& a, std::string_view name);
float real(const retroeng::JsonItem& a, std::string_view name);
std::string text(const retroeng::JsonItem& a, std::string_view name);
std::optional<std::string> opt_text(const retroeng::JsonItem& a,
                                    std::string_view name);
bool flag(const retroeng::JsonItem& a, std::string_view name);
std::vector<std::string> words(const retroeng::JsonItem& a, std::string_view name);

/// "keys" (an array) or "key" (one): the entity keys a tool acts on.
std::vector<int> keys(const retroeng::JsonItem& a);

}  // namespace mcp_args
}  // namespace skynet::editor
