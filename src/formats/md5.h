#pragma once

// MD5 (RFC 1321), as RetroEng's world files and SkyNET's bakes name inputs:
// Convert.ToHexStringLower(MD5.HashData(bytes)) in the C# port.

#include <array>
#include <cstdint>
#include <string>

#include "formats/bytes.h"

namespace skynet::formats {

/// The 16-byte digest of `bytes`.
std::array<std::uint8_t, 16> md5(ByteSpan bytes);

/// The digest as 32 lower-case hex digits ("" for an absent input).
std::string md5_hex(ByteSpan bytes);

}  // namespace skynet::formats
