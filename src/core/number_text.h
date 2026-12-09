#pragma once

// Decimal text to double without std::from_chars: Apple's libc++ has only the
// integer overloads. The game never calls setlocale, so strtod reads '.' as
// the decimal point (the "C" locale) on every platform.
//
//   double d = 0.0;
//   parse_double(text, text + 5, d);   // "0.015" -> 0.015, true

namespace skynet {

/// True when the whole of [first, last) is one number, stored in `out`.
bool parse_double(const char* first, const char* last, double& out);

}  // namespace skynet
