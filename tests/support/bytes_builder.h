#pragma once

// A tiny little-endian byte builder for the tests that hand-assemble format
// files (the C# tests have the same helper named Bytes).

#include <cstdint>
#include <string_view>
#include <vector>

#include "formats/bytes.h"

namespace skynet_tests {

class Bytes {
public:
    Bytes& u8(int value) {
        data_.push_back(static_cast<std::uint8_t>(value));
        return *this;
    }
    Bytes& u16(int value) {
        u8(value & 0xFF);
        u8((value >> 8) & 0xFF);
        return *this;
    }
    Bytes& u32(std::uint32_t value) {
        for (int i = 0; i < 4; ++i) {
            u8(static_cast<int>((value >> (8 * i)) & 0xFF));
        }
        return *this;
    }
    Bytes& zeros(std::size_t count) {
        data_.insert(data_.end(), count, 0);
        return *this;
    }
    Bytes& pad_to(std::size_t size) {
        if (data_.size() < size) {
            data_.resize(size, 0);
        }
        return *this;
    }
    Bytes& ascii(std::string_view text) {
        data_.insert(data_.end(), text.begin(), text.end());
        return *this;
    }
    Bytes& raw(const std::uint8_t* bytes, std::size_t count) {
        data_.insert(data_.end(), bytes, bytes + count);
        return *this;
    }

    std::size_t size() const { return data_.size(); }
    std::vector<std::uint8_t>& data() { return data_; }
    const std::vector<std::uint8_t>& data() const { return data_; }
    operator skynet::formats::ByteSpan() const {
        return skynet::formats::ByteSpan{data_};
    }

private:
    std::vector<std::uint8_t> data_;
};

}  // namespace skynet_tests
