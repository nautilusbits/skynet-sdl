#include "world/lights/light_json.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

namespace skynet::lights {

using retroeng::JsonItem;
using retroeng::JsonMember;
using retroeng::JsonPtr;
using retroeng::Vec3;

std::optional<float> LightJson::float_of(const JsonItem& object,
                                              std::string_view name) {
    const JsonItem* value = object.opt(name);
    if (value == nullptr) {
        return std::nullopt;
    }

    const float number = static_cast<float>(value->as_double());
    if (std::isfinite(number) && number >= 0.0f) {
        return number;
    }
    throw value->error("\"" + std::string(name) +
                       "\" must be a number 0 or more");
}

std::optional<Vec3> LightJson::colour_of(const JsonItem& object,
                                              std::string_view name) {
    const JsonItem* value = object.opt(name);
    if (value == nullptr) {
        return std::nullopt;
    }

    const std::vector<JsonPtr>& items = value->items();
    if (items.size() != 3) {
        throw value->error("\"" + std::string(name) +
                           "\" is [r, g, b], 0-1 each");
    }

    const auto channel = [](const JsonItem& item) {
        return std::clamp(static_cast<float>(item.as_double()), 0.0f, 4.0f);
    };
    return Vec3{channel(*items[0]), channel(*items[1]), channel(*items[2])};
}

void LightJson::only(const JsonItem& object,
                          std::initializer_list<std::string_view> names) {
    for (const JsonMember& m : object.members()) {
        bool found = false;
        for (std::string_view name : names) {
            if (m.first == name) {
                found = true;
                break;
            }
        }
        if (found) {
            continue;
        }

        std::string joined;
        for (std::string_view name : names) {
            if (!joined.empty()) {
                joined += ", ";
            }
            joined += name;
        }
        throw m.second->error("\"" + m.first + "\" is not one of " + joined);
    }
}

}  // namespace skynet::lights
