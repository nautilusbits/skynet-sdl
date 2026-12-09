#pragma once

// The Details panel's widgets: the choice combo with its filter box, and the
// one number or text being edited.

#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "editor/entity_details.h"

namespace skynet::editor {

class DetailWidgets {
public:
    /// A combo of `choices` showing `preview`; the one picked.
    std::optional<int> combo(const std::string& preview,
                             const std::vector<DetailChoice>& choices,
                             std::optional<int> current);

    /// The number being dragged: (the row's key, its value), and the text
    /// buffer: (property, text).
    std::optional<std::pair<std::string, int>> edit;
    std::optional<std::pair<std::string, std::string>> text;

private:
    std::string filter_;
};

}  // namespace skynet::editor
