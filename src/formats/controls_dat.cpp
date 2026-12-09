#include "formats/controls_dat.h"

#include <utility>

namespace skynet::formats {
namespace {

constexpr std::array<const char*, 17> k_actions = {
    "forward", "back",   "turn_left", "turn_right", "left",    "right",
    "fire",    "throw",  "activate",  "slide",      "sprint",  "up",
    "down",    "look_up", "look_down", "center_view", "automap",
};

}  // namespace

const std::array<const char*, 17>& ControlsDat::actions() { return k_actions; }

std::optional<ControlsDat> ControlsDat::parse(ByteSpan bytes) {
    if (bytes.size < static_cast<std::size_t>(bindings_size)) {
        return std::nullopt;
    }

    std::vector<int> codes;
    codes.reserve(bindings);
    for (int i = 0; i < bindings; ++i) {
        codes.push_back(read_i32(bytes, static_cast<std::size_t>(i) * 4));
    }
    return ControlsDat(std::move(codes),
                       bytes.slice(bindings_size).to_vector());
}

int ControlsDat::scancode_of(std::string_view action) const {
    for (std::size_t i = 0; i < k_actions.size(); ++i) {
        if (action == k_actions[i]) {
            return scancodes_[i];
        }
    }
    return -1;
}

}  // namespace skynet::formats
