#pragma once

// Little-endian reads and a non-owning byte view for the format readers. The
// C# readers take ReadOnlySpan<byte>; ByteSpan is the same view without a
// dependency on C++20's std::span.

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace skynet::formats {

struct ByteSpan {
    const std::uint8_t* data = nullptr;
    std::size_t size = 0;

    constexpr ByteSpan() = default;
    constexpr ByteSpan(const std::uint8_t* data_, std::size_t size_)
        : data(data_), size(size_) {}

    ByteSpan(const std::vector<std::uint8_t>& bytes)
        : data(bytes.data()), size(bytes.size()) {}

    const std::uint8_t* begin() const { return data; }
    const std::uint8_t* end() const { return data + size; }
    std::uint8_t operator[](std::size_t at) const { return data[at]; }

    ByteSpan slice(std::size_t offset) const {
        return offset <= size ? ByteSpan{data + offset, size - offset} : ByteSpan{};
    }
    ByteSpan slice(std::size_t offset, std::size_t count) const {
        if (offset > size) {
            return {};
        }
        return ByteSpan{data + offset, count < size - offset ? count : size - offset};
    }

    std::vector<std::uint8_t> to_vector() const {
        return std::vector<std::uint8_t>(data, data + size);
    }
};

/// The same view over bytes a caller may write (an image made in place).
struct MutableByteSpan {
    std::uint8_t* data = nullptr;
    std::size_t size = 0;

    constexpr MutableByteSpan() = default;
    constexpr MutableByteSpan(std::uint8_t* data_, std::size_t size_)
        : data(data_), size(size_) {}

    MutableByteSpan(std::vector<std::uint8_t>& bytes)
        : data(bytes.data()), size(bytes.size()) {}

    std::uint8_t* begin() const { return data; }
    std::uint8_t* end() const { return data + size; }
    std::uint8_t& operator[](std::size_t at) const { return data[at]; }

    MutableByteSpan subspan(std::size_t offset) const {
        return offset <= size
                   ? MutableByteSpan{data + offset, size - offset}
                   : MutableByteSpan{};
    }
    MutableByteSpan subspan(std::size_t offset, std::size_t count) const {
        if (offset > size) {
            return {};
        }
        return MutableByteSpan{data + offset,
                               count < size - offset ? count : size - offset};
    }
};

/// u16 little-endian at `offset`; 0 when out of range (callers validate first).
inline std::uint16_t read_u16(ByteSpan bytes, std::size_t offset) {
    if (offset + 2 > bytes.size) {
        return 0;
    }
    return static_cast<std::uint16_t>(bytes[offset] |
                                      (bytes[offset + 1] << 8));
}

inline std::uint32_t read_u32(ByteSpan bytes, std::size_t offset) {
    if (offset + 4 > bytes.size) {
        return 0;
    }
    return static_cast<std::uint32_t>(bytes[offset]) |
           (static_cast<std::uint32_t>(bytes[offset + 1]) << 8) |
           (static_cast<std::uint32_t>(bytes[offset + 2]) << 16) |
           (static_cast<std::uint32_t>(bytes[offset + 3]) << 24);
}

inline std::int16_t read_i16(ByteSpan bytes, std::size_t offset) {
    return static_cast<std::int16_t>(read_u16(bytes, offset));
}

inline std::int32_t read_i32(ByteSpan bytes, std::size_t offset) {
    return static_cast<std::int32_t>(read_u32(bytes, offset));
}

inline float read_f32(ByteSpan bytes, std::size_t offset) {
    const std::uint32_t bits = read_u32(bytes, offset);
    float value = 0.0f;
    std::memcpy(&value, &bits, sizeof(value));
    return value;
}

/// A NUL-terminated string at `offset`, read as Latin-1 (the DOS file names).
inline std::string read_c_string(ByteSpan bytes, std::size_t offset,
                                 std::size_t limit = 0) {
    std::string text;
    const std::size_t stop =
        limit != 0 && offset + limit < bytes.size ? offset + limit : bytes.size;
    for (std::size_t i = offset; i < stop && bytes[i] != 0; ++i) {
        text.push_back(static_cast<char>(bytes[i]));
    }
    return text;
}

}  // namespace skynet::formats
