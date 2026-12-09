#pragma once

// Port of SkyNet.Formats/ControlsDat.cs: CONTROLS.DAT, the DOS key bindings
// of the CONTROL CONFIGURATION screen (17 bind boxes). It lives in the game's
// install folder, not the data folder. Both shipped files are 154 bytes:
// 17 little-endian i32 scancodes at +0x00, then 86 bytes not decoded here.

#include <array>
#include <cstdint>
#include <optional>
#include <string_view>
#include <vector>

#include "formats/bytes.h"

namespace skynet::formats {

class ControlsDat {
public:
    static constexpr int bindings = 17;
    static constexpr int bindings_size = bindings * 4;
    static constexpr int shipped_size = 154;

    /// The action of each slot, in the Godot port's 17-action order.
    static const std::array<const char*, 17>& actions();

    /// Parse; nullopt when shorter than the 68 bytes of scancodes.
    static std::optional<ControlsDat> parse(ByteSpan bytes);

    const std::vector<int>& scancodes() const { return scancodes_; }
    /// The bytes after the 17 scancodes, kept as read.
    const std::vector<std::uint8_t>& trailer() const { return trailer_; }

    int operator[](int slot) const {
        return scancodes_.at(static_cast<std::size_t>(slot));
    }

    int scancode_of(std::string_view action) const;

private:
    ControlsDat(std::vector<int> scancodes, std::vector<std::uint8_t> trailer)
        : scancodes_(std::move(scancodes)), trailer_(std::move(trailer)) {}

    std::vector<int> scancodes_;
    std::vector<std::uint8_t> trailer_;
};

}  // namespace skynet::formats
