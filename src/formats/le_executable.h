#pragma once

// Port of SkyNet.Formats/LeExecutable.cs: the game's DOS/4G LE executable, read
// as a static image so the tables in it can be parsed. SKYNET.EXE is a bound
// executable: DOS/4GW comes first, then the application's own MZ stub whose
// e_lfanew (+0x3C) points at the "LE" header. The header's data-pages offset is
// relative to that stub, not to the start of the file. Pointers stored as data
// in object 2 are object-relative: the true VA is the raw dword + 0x30000.

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "formats/bytes.h"

namespace skynet::formats {

/// One object (segment) of an LE image: where its bytes sit in the file and
/// where they load.
struct LeObject {
    int number = 0;
    std::uint32_t virtual_size = 0;
    std::uint32_t base_va = 0;
    std::uint32_t flags = 0;
    int file_offset = 0;
    int file_size = 0;

    bool operator==(const LeObject& other) const {
        return number == other.number &&
               virtual_size == other.virtual_size &&
               base_va == other.base_va && flags == other.flags &&
               file_offset == other.file_offset &&
               file_size == other.file_size;
    }
};

class LeExecutable {
public:
    /// Find the bound LE image; nullopt when the bytes hold none.
    static std::optional<LeExecutable> parse(ByteSpan bytes);

    int stub_offset() const { return stub_offset_; }
    int header_offset() const { return header_offset_; }
    const std::vector<LeObject>& objects() const { return objects_; }
    /// "1.01", "1.00", or nullopt when no "SkyNet vX.YY" string is in the image.
    const std::optional<std::string>& skynet_version() const {
        return version_;
    }

    /// File offset of a VA inside an object's loaded bytes; -1 when outside
    /// every object's file data.
    int file_offset_of(std::uint32_t va, int size = 1) const;
    bool contains(std::uint32_t va, int size = 1) const {
        return file_offset_of(va, size) >= 0;
    }

    /// Throws std::out_of_range when the VA is outside the image.
    ByteSpan bytes(std::uint32_t va, int size) const;
    std::uint32_t u32(std::uint32_t va) const;
    std::int32_t i32(std::uint32_t va) const;
    std::uint16_t u16(std::uint32_t va) const;
    /// NUL-terminated Latin-1 string at a VA (at most 256 bytes).
    std::string c_string(std::uint32_t va) const;

private:
    LeExecutable() = default;

    static std::optional<LeExecutable> build(ByteSpan bytes, int stub, int le);

    std::vector<std::uint8_t> file_;
    int stub_offset_ = 0;
    int header_offset_ = 0;
    std::vector<LeObject> objects_;
    std::optional<std::string> version_;
};

}  // namespace skynet::formats
