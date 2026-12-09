#include "editor/outliner_filter.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <string>

#include "data/game_tables.h"

namespace skynet::editor {
namespace {

bool starts_with_ignore_case(const std::string& text, const std::string& prefix) {
    if (text.size() < prefix.size()) {
        return false;
    }
    for (std::size_t i = 0; i < prefix.size(); ++i) {
        if (std::tolower(static_cast<unsigned char>(text[i])) !=
            std::tolower(static_cast<unsigned char>(prefix[i]))) {
            return false;
        }
    }
    return true;
}

bool contains_ignore_case(const std::string& text, const std::string& part) {
    if (part.empty()) {
        return true;
    }
    std::string haystack = text;
    std::string needle = part;
    std::transform(haystack.begin(), haystack.end(), haystack.begin(),
                   [](unsigned char c) {
                       return static_cast<char>(std::tolower(c));
                   });
    std::transform(needle.begin(), needle.end(), needle.begin(),
                   [](unsigned char c) {
                       return static_cast<char>(std::tolower(c));
                   });
    return haystack.find(needle) != std::string::npos;
}

}  // namespace

OutlinerFilter::OutlinerFilter(std::function<std::string(int)> robot_name)
    : robot_name_(robot_name ? std::move(robot_name) : default_robot_name) {}

void OutlinerFilter::set_text(std::string value) {
    text_ = std::move(value);
    words_.clear();
    std::size_t at = 0;
    while (at < text_.size()) {
        while (at < text_.size() &&
               std::isspace(static_cast<unsigned char>(text_[at]))) {
            ++at;
        }
        const std::size_t start = at;
        while (at < text_.size() &&
               !std::isspace(static_cast<unsigned char>(text_[at]))) {
            ++at;
        }
        if (at > start) {
            words_.push_back(text_.substr(start, at - start));
        }
    }
}

bool OutlinerFilter::matches(const formats::MapFile& map,
                             const formats::MapEntity& entity) const {
    const EntityKind kind = EditorWorld::kind_of(entity);
    if (!kinds_.empty() && kinds_.count(kind) == 0) {
        return false;
    }
    for (const std::string& text : words_) {
        if (!word(map, entity, kind, text)) {
            return false;
        }
    }
    return true;
}

std::vector<formats::MapEntity> OutlinerFilter::matching(
    const formats::MapFile& map,
    const std::vector<formats::MapEntity>& entities) const {
    std::vector<formats::MapEntity> result;
    for (const formats::MapEntity& e : entities) {
        if (matches(map, e)) {
            result.push_back(e);
        }
    }
    return result;
}

std::vector<int> OutlinerFilter::selection(
    const formats::MapFile& map, const std::vector<formats::MapEntity>& entities,
    const std::set<int>& skip) const {
    std::vector<int> keys;
    for (const formats::MapEntity& e : entities) {
        if (skip.count(e.file_offset) == 0 && matches(map, e)) {
            keys.push_back(e.file_offset);
        }
    }
    std::sort(keys.begin(), keys.end());
    return keys;
}

bool OutlinerFilter::word(const formats::MapFile& map,
                          const formats::MapEntity& entity, EntityKind kind,
                          const std::string& text) const {
    if (!text.empty() && text[0] == '@') {
        const std::optional<int> key = number(text.substr(1));
        return key && *key == entity.file_offset;
    }

    static const std::string act_prefix = "act:";
    if (starts_with_ignore_case(text, act_prefix)) {
        const std::optional<int> act = number(text.substr(act_prefix.size()));
        return act && *act == entity.act_type;
    }

    static const std::string type_prefix = "type:";
    if (starts_with_ignore_case(text, type_prefix)) {
        const std::optional<int> type =
            number(text.substr(type_prefix.size()));
        return type && kind == EntityKind::Robot && entity.enemy_type == *type;
    }

    // The row's label, its kind and, for a robot, its type's name.
    const std::string robot =
        kind == EntityKind::Robot ? robot_name_(entity.enemy_type) : "";
    return contains_ignore_case(EditorWorld::label(map, entity), text) ||
           contains_ignore_case(kind_name(kind), text) ||
           contains_ignore_case(robot, text);
}

std::optional<int> OutlinerFilter::number(const std::string& text) {
    if (text.empty()) {
        return std::nullopt;
    }
    int base = 10;
    std::size_t at = 0;
    if (text.size() > 2 && text[0] == '0' &&
        (text[1] == 'x' || text[1] == 'X')) {
        base = 16;
        at = 2;
    }
    if (at >= text.size()) {
        return std::nullopt;
    }
    char* end = nullptr;
    const long long value =
        std::strtoll(text.c_str() + at, &end, base);
    if (end == nullptr || *end != '\0') {
        return std::nullopt;
    }
    return static_cast<int>(value);
}

std::string OutlinerFilter::default_robot_name(int type) {
    const auto ais = data::GameTables::ais();
    if (!ais || type < 0 ||
        static_cast<std::size_t>(type) >= ais->types().size()) {
        return {};
    }
    const formats::EnemyType& row = ais->types()[type];
    return row.index == type ? row.name : std::string();
}

}  // namespace skynet::editor
