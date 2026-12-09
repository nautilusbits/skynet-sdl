#pragma once

// What the next click in the view does in place of selecting.

#include <optional>
#include <string>
#include <utility>

#include "editor/place_palette.h"

namespace skynet::editor {

struct ViewClick {
    /// The palette item armed: the next viewport click puts it down.
    std::optional<PlaceItem> armed;
    /// A link's record (its layer and key): the next entity clicked becomes
    /// its next (Pick in view, Details' Trigger section).
    std::optional<std::pair<std::string, int>> link_from;
};

}  // namespace skynet::editor
