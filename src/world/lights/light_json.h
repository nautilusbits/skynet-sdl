#pragma once

// The readers the lights' JSON files (lights/*.json) share.

#include <initializer_list>
#include <optional>
#include <string_view>

#include "retroeng/core/json.h"
#include "retroeng/core/math.h"

namespace skynet::lights {

struct LightJson {
    /// An optional number 0 or more; throws when it is negative or not finite.
    static std::optional<float> float_of(const retroeng::JsonItem& object,
                                         std::string_view name);
    /// An optional [r, g, b], each clamped to 0-4.
    static std::optional<retroeng::Vec3> colour_of(const retroeng::JsonItem& object,
                                         std::string_view name);
    /// Throws when `object` has a member not in `names`.
    static void only(const retroeng::JsonItem& object,
                     std::initializer_list<std::string_view> names);
};

}  // namespace skynet::lights
