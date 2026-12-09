// Port of SkyNet.Game/Net/BotTraits.cs.

#include "net/bot_traits.h"

#include <algorithm>
#include <array>
#include <utility>

namespace skynet::net {

namespace {

/// Per DmServer::bot_names() entry: who they are.
const std::array<std::pair<std::string_view, BotTraits>, 12>& by_name() {
    //                         acc    react  aim    aggr   caut   veh    item   straf  camp   jump
    static const std::array<std::pair<std::string_view, BotTraits>, 12> table{{
        {"T-800", {0.70f, 0.40f, 0.60f, 0.90f, 0.10f, 0.50f, 0.30f, 0.20f, 0.10f, 0.10f}},
        {"T-600", {0.40f, 0.30f, 0.30f, 0.80f, 0.20f, 0.30f, 0.30f, 0.20f, 0.20f, 0.10f}},
        {"HK-UNIT", {0.60f, 0.60f, 0.70f, 0.60f, 0.40f, 1.00f, 0.30f, 0.50f, 0.10f, 0.20f}},
        {"SKYNET", {0.80f, 0.70f, 0.90f, 0.50f, 0.60f, 0.70f, 0.70f, 0.60f, 0.30f, 0.30f}},
        {"CYBERDYNE", {0.50f, 0.50f, 0.50f, 0.40f, 0.70f, 0.60f, 0.90f, 0.50f, 0.40f, 0.30f}},
        {"ENDO", {0.60f, 0.50f, 0.40f, 0.70f, 0.30f, 0.40f, 0.40f, 0.40f, 0.20f, 0.20f}},
        {"T-1000", {0.70f, 0.80f, 0.70f, 0.80f, 0.30f, 0.40f, 0.50f, 0.90f, 0.10f, 0.70f}},
        {"SERIES 800", {0.60f, 0.50f, 0.60f, 0.60f, 0.40f, 0.50f, 0.50f, 0.40f, 0.30f, 0.20f}},
        {"DYSON", {0.40f, 0.50f, 0.50f, 0.20f, 0.90f, 0.60f, 0.80f, 0.60f, 0.70f, 0.30f}},
        {"REESE", {0.60f, 0.70f, 0.60f, 0.70f, 0.50f, 0.80f, 0.60f, 0.80f, 0.10f, 0.60f}},
        {"CONNOR", {0.70f, 0.60f, 0.80f, 0.50f, 0.70f, 0.90f, 0.70f, 0.70f, 0.30f, 0.50f}},
        {"MARCUS", {0.50f, 0.60f, 0.50f, 0.90f, 0.20f, 0.70f, 0.40f, 0.60f, 0.10f, 0.40f}},
    }};
    return table;
}

const BotTraits* find(std::string_view name) {
    for (const auto& [key, traits] : by_name()) {
        if (key == name) {
            return &traits;
        }
    }
    return nullptr;
}

}  // namespace

BotTraits BotTraits::for_name(std::string_view name) {
    if (const BotTraits* t = find(name)) {
        return *t;
    }

    // A numbered duplicate: the name before its last dash.
    const std::size_t dash = name.rfind('-');
    if (dash == std::string_view::npos || dash == 0) {
        return average();
    }

    const BotTraits* t = find(name.substr(0, dash));
    return t != nullptr ? *t : average();
}

float BotTraits::lerp(float low, float high, float trait) {
    return low + (high - low) * std::clamp(trait, 0.0f, 1.0f);
}

}  // namespace skynet::net
