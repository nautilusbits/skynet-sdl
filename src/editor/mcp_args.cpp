#include "editor/mcp_args.h"

#include <string_view>
#include <utility>

namespace skynet::editor::mcp_args {

namespace {

using retroeng::JsonItem;

constexpr std::string_view array_suffix = "[]";

// "integer[]": an array of integers.
JsonItem type_schema(const std::string& type) {
    JsonItem result = JsonItem::new_object();
    if (type.size() >= array_suffix.size() &&
        std::string_view(type).substr(type.size() - array_suffix.size()) ==
            array_suffix) {
        result.add("type", "array");
        JsonItem items = JsonItem::new_object();
        items.add("type",
                  type.substr(0, type.size() - array_suffix.size()));
        result.add("items", std::move(items));
    } else {
        result.add("type", type);
    }
    return result;
}

}  // namespace

std::string schema(const std::vector<McpArg>& args) {
    JsonItem properties = JsonItem::new_object();
    for (const McpArg& a : args) {
        JsonItem property = type_schema(a.type);
        property.add("description", a.description);
        properties.add(a.name, std::move(property));
    }

    JsonItem schema = JsonItem::new_object();
    schema.add("type", "object");
    schema.add("properties", std::move(properties));

    std::vector<JsonItem> required;
    for (const McpArg& a : args) {
        if (a.required) {
            required.emplace_back(a.name);
        }
    }
    if (!required.empty()) {
        schema.add("required", JsonItem::new_array(std::move(required)));
    }

    return schema.to_string();
}

int integer(const JsonItem& a, std::string_view name) {
    return a.member(name).as_int();
}

std::optional<int> opt_int(const JsonItem& a, std::string_view name) {
    if (const JsonItem* value = a.opt(name)) {
        return value->as_int();
    }
    return std::nullopt;
}

std::optional<float> opt_float(const JsonItem& a, std::string_view name) {
    if (const JsonItem* value = a.opt(name)) {
        return static_cast<float>(value->as_double());
    }
    return std::nullopt;
}

float real(const JsonItem& a, std::string_view name) {
    return static_cast<float>(a.member(name).as_double());
}

std::string text(const JsonItem& a, std::string_view name) {
    return a.member(name).as_string();
}

std::optional<std::string> opt_text(const JsonItem& a, std::string_view name) {
    if (const JsonItem* value = a.opt(name)) {
        return value->as_string();
    }
    return std::nullopt;
}

bool flag(const JsonItem& a, std::string_view name) {
    const JsonItem* value = a.opt(name);
    return value != nullptr && value->as_bool();
}

std::vector<std::string> words(const JsonItem& a, std::string_view name) {
    if (const JsonItem* value = a.opt(name)) {
        return value->to_array(
            [](const JsonItem& item) { return item.as_string(); });
    }
    return {};
}

std::vector<int> keys(const JsonItem& a) {
    if (const JsonItem* values = a.opt("keys")) {
        return values->to_array(
            [](const JsonItem& item) { return item.as_int(); });
    }
    return {integer(a, "key")};
}

}  // namespace skynet::editor::mcp_args
