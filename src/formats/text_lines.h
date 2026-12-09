#pragma once

// Port of the C# TextLines helper: line handling shared by the text formats
// (PRS, TRANSFRM.PRS, briefing TXT).

#include <string>
#include <string_view>
#include <vector>

#include "formats/bytes.h"

namespace skynet::formats::text_lines {

/// The file as one-byte characters up to the first NUL, split on '\n', each
/// line stripped of leading and trailing characters at or below ' ' (so CR LF
/// and LF both work).
std::vector<std::string> split(ByteSpan bytes);

std::string strip(std::string_view text);

/// A whole line in square brackets: a section header or a tag.
bool is_bracketed(std::string_view line);

std::string to_lower(std::string_view text);

}  // namespace skynet::formats::text_lines
