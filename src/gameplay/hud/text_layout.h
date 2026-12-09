#pragma once

// Port of SkyNet.Game/Hud/TextLayout.cs: DOS's message word-wrap
// (FUN_0012daa8, SKYNET.EXE v1.01).

#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace skynet::hud {

/// Pixels `c` advances in the font the text is drawn with.
using Advance = std::function<int(char)>;

/// Greedy wrap to `width_px`: line breaks and CRs become spaces; a break is
/// "\r\n" after the last space of the line once the next character would reach
/// the width; a word with no space before it breaks where it is. The result
/// keeps DOS's "\r\n" breaks: the stream the typewriter types.
std::string wrap(std::string_view text, const Advance& advance, int width_px);

/// The lines of a wrapped stream, breaks removed.
std::vector<std::string> lines(std::string_view wrapped);

}  // namespace skynet::hud
