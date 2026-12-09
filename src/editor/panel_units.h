#pragma once

// The units a panel shows a stored DOS value in, and back:
//
//   Degrees   DOS angle units, 2048 a turn          512  <-> 90.0
//   Height    DOS y, down positive: world height    -900 <-> 900
//   Plain     as stored
//
// An edit stores a new value only when it differs from the one it started
// from: a drag that ends where it began is no edit (no undo step, no unsaved
// mark).

#include <optional>

namespace skynet::editor {

enum class PanelUnit { Plain, Degrees, Height };

namespace panel_units {

/// `stored` as the panel shows it.
double shown(PanelUnit unit, int stored);

/// The stored value `shown` stands for; nothing when it is `before`.
std::optional<int> edited(PanelUnit unit, int before, double shown);

}  // namespace panel_units

}  // namespace skynet::editor
