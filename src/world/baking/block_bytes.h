#pragma once

// Little-endian writing and reading for the baked formats (MapBlock.cs and
// MapGround.cs write through System.IO.BinaryWriter, which is little-endian):
// the same calls, with std::runtime_error in place of InvalidDataException and
// EndOfStreamException. Internal to the baking sources.

#include <cstdint>
#include <cstring>
#include <stdexcept>
#include <string>
#include <vector>

#include "formats/bytes.h"

namespace skynet::baking::detail {

/// The data ends before a value: EndOfStreamException in the C# readers.
struct CutShort : std::runtime_error {
    CutShort() : std::runtime_error("cut short") {}
};

/// A length or item count that does not fit in the data left: the readers'
/// InvalidDataException for Count().
struct BadCount : std::runtime_error {
    BadCount() : std::runtime_error("a bad count") {}
};

/// Appends little-endian values to a byte vector.
class ByteWriter {
public:
    void u8(std::uint8_t value) { bytes_.push_back(value); }

    void u16(std::uint16_t value) {
        bytes_.push_back(static_cast<std::uint8_t>(value));
        bytes_.push_back(static_cast<std::uint8_t>(value >> 8));
    }

    void u32(std::uint32_t value) {
        for (int i = 0; i < 4; ++i) {
            bytes_.push_back(static_cast<std::uint8_t>(value >> (8 * i)));
        }
    }

    void i32(std::int32_t value) { u32(static_cast<std::uint32_t>(value)); }

    void i64(std::int64_t value) {
        for (int i = 0; i < 8; ++i) {
            bytes_.push_back(static_cast<std::uint8_t>(
                static_cast<std::uint64_t>(value) >> (8 * i)));
        }
    }

    void f32(float value) {
        std::uint32_t bits = 0;
        std::memcpy(&bits, &value, sizeof(bits));
        u32(bits);
    }

    /// `count` zero bytes.
    void zeros(std::size_t count) { bytes_.insert(bytes_.end(), count, 0); }

    void raw(formats::ByteSpan data) {
        bytes_.insert(bytes_.end(), data.begin(), data.end());
    }

    /// The four Magic bytes (`"SNMB"u8`).
    void magic(const char* tag) {
        for (int i = 0; i < 4; ++i) {
            bytes_.push_back(static_cast<std::uint8_t>(tag[i]));
        }
    }

    /// A length-prefixed UTF-8 string (BinaryWriter.Write(string) of a byte[]:
    /// int length, then the bytes).
    void str(const std::string& text) {
        i32(static_cast<std::int32_t>(text.size()));
        raw(formats::ByteSpan(reinterpret_cast<const std::uint8_t*>(text.data()),
                              text.size()));
    }

    std::size_t size() const { return bytes_.size(); }
    std::vector<std::uint8_t>& bytes() { return bytes_; }
    std::vector<std::uint8_t> take() { return std::move(bytes_); }

private:
    std::vector<std::uint8_t> bytes_;
};

/// Reads little-endian values from a view, throwing when the data is cut short
/// or a count does not fit in what is left.
class ByteReader {
public:
    explicit ByteReader(formats::ByteSpan bytes) : bytes_(bytes) {}

    std::size_t position() const { return position_; }
    std::size_t remaining() const { return bytes_.size - position_; }

    void skip(std::size_t count) {
        need(count);
        position_ += count;
    }

    template <typename T>
    T value() {
        need(sizeof(T));
        T out{};
        std::memcpy(&out, bytes_.data + position_, sizeof(T));
        position_ += sizeof(T);
        return out;
    }

    std::uint8_t u8() { return value<std::uint8_t>(); }
    std::uint16_t u16() { return value<std::uint16_t>(); }
    std::uint32_t u32() { return value<std::uint32_t>(); }
    std::int32_t i32() { return value<std::int32_t>(); }
    std::int64_t i64() { return value<std::int64_t>(); }
    float f32() { return value<float>(); }

    /// `count` bytes.
    formats::ByteSpan raw(std::size_t count) {
        need(count);
        const formats::ByteSpan out = bytes_.slice(position_, count);
        position_ += count;
        return out;
    }

    /// A count (BinaryReader.ReadInt32) of items: 0 <= count <= bytes left
    /// (`Count` in the C# readers), the body's own check left to the caller.
    int count(std::size_t item_size) {
        const std::int32_t value = i32();
        if (value < 0 ||
            static_cast<std::size_t>(value) >
                (item_size == 0 ? remaining() : remaining() / item_size)) {
            throw BadCount();
        }
        return value;
    }

    /// Like count(), for a variable-size item (a string's bytes): 0 <= count <=
    /// bytes left.
    int count_of_bytes() {
        const std::int32_t value = i32();
        if (value < 0 || static_cast<std::size_t>(value) > remaining()) {
            throw BadCount();
        }
        return value;
    }

    std::string str() {
        const formats::ByteSpan bytes = raw(static_cast<std::size_t>(count_of_bytes()));
        return std::string(reinterpret_cast<const char*>(bytes.data), bytes.size);
    }

private:
    void need(std::size_t count) const {
        if (count > remaining()) {
            throw CutShort();
        }
    }

    formats::ByteSpan bytes_;
    std::size_t position_ = 0;
};

}  // namespace skynet::baking::detail
