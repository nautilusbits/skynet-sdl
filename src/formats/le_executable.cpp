#include "formats/le_executable.h"

#include <algorithm>
#include <cstring>
#include <stdexcept>
#include <utility>

namespace skynet::formats {
namespace {

/// bytes[from..].IndexOf("MZ"), as an index relative to `from`.
std::int64_t find_mz(ByteSpan bytes, std::size_t from) {
    if (from + 2 > bytes.size) {
        return -1;
    }
    for (std::size_t i = from; i + 2 <= bytes.size; ++i) {
        if (bytes[i] == 'M' && bytes[i + 1] == 'Z') {
            return static_cast<std::int64_t>(i - from);
        }
    }
    return -1;
}

}  // namespace

std::optional<LeExecutable> LeExecutable::parse(ByteSpan bytes) {
    if (bytes.size < 0x40 || bytes[0] != 'M' || bytes[1] != 'Z') {
        return std::nullopt;
    }

    // Every MZ whose e_lfanew lands on "LE\0\0" is a candidate; the first one
    // wins.
    for (std::int64_t mz = 0;
         mz >= 0 && mz + 0x40 <= static_cast<std::int64_t>(bytes.size);) {
        if (bytes[static_cast<std::size_t>(mz)] == 'M' &&
            bytes[static_cast<std::size_t>(mz) + 1] == 'Z') {
            const std::int64_t le =
                mz + read_u32(bytes, static_cast<std::size_t>(mz) + 0x3C);
            if (le >= 0 &&
                le + 0xB0 <= static_cast<std::int64_t>(bytes.size) &&
                bytes[static_cast<std::size_t>(le)] == 'L' &&
                bytes[static_cast<std::size_t>(le) + 1] == 'E' &&
                bytes[static_cast<std::size_t>(le) + 2] == 0 &&
                bytes[static_cast<std::size_t>(le) + 3] == 0) {
                return build(bytes, static_cast<int>(mz), static_cast<int>(le));
            }
        }
        const std::int64_t next =
            find_mz(bytes, static_cast<std::size_t>(mz) + 1);
        mz = next < 0 ? -1 : mz + 1 + next;
    }
    return std::nullopt;
}

std::optional<LeExecutable> LeExecutable::build(ByteSpan bytes, int stub,
                                                int le) {
    const auto u = [&](std::size_t offset) {
        return read_u32(bytes, offset);
    };
    const std::uint32_t page_size =
        u(static_cast<std::size_t>(le) + 0x28);
    const std::uint32_t last_page =
        u(static_cast<std::size_t>(le) + 0x2C);
    const std::uint32_t object_table =
        u(static_cast<std::size_t>(le) + 0x40);
    const std::uint32_t object_count =
        u(static_cast<std::size_t>(le) + 0x44);
    const std::uint32_t page_count =
        u(static_cast<std::size_t>(le) + 0x14);
    const std::int64_t data_pages =
        stub + static_cast<std::int64_t>(
                   u(static_cast<std::size_t>(le) + 0x80));
    if (page_size == 0 || object_count == 0 || object_count > 64) {
        return std::nullopt;
    }

    LeExecutable exe;
    exe.file_ = bytes.to_vector();
    exe.stub_offset_ = stub;
    exe.header_offset_ = le;

    const auto file_size = static_cast<std::int64_t>(exe.file_.size());
    for (std::uint32_t i = 0; i < object_count; ++i) {
        const std::int64_t o = static_cast<std::int64_t>(le) + object_table +
                               static_cast<std::int64_t>(i) * 24;
        if (o + 24 > file_size) {
            return std::nullopt;
        }
        const auto at = [&](std::size_t extra) {
            return read_u32(bytes, static_cast<std::size_t>(o) + extra);
        };
        const std::uint32_t vsize = at(0);
        const std::uint32_t base_va = at(4);
        const std::uint32_t flags = at(8);
        const std::uint32_t first = at(12);
        const std::uint32_t count = at(16);

        std::int64_t offset =
            data_pages + static_cast<std::int64_t>(first - 1) *
                             static_cast<std::int64_t>(page_size);
        std::int64_t size =
            static_cast<std::int64_t>(count) * page_size;
        if (count > 0 && first + count - 1 == page_count) {
            size -= static_cast<std::int64_t>(page_size) - last_page;
        }
        size = std::clamp(std::min(size, file_size - offset),
                          static_cast<std::int64_t>(0),
                          static_cast<std::int64_t>(0x7FFFFFFF));
        offset = std::min(offset, file_size);

        LeObject object;
        object.number = static_cast<int>(i) + 1;
        object.virtual_size = vsize;
        object.base_va = base_va;
        object.flags = flags;
        object.file_offset = static_cast<int>(offset);
        object.file_size = static_cast<int>(size);
        exe.objects_.push_back(object);
    }

    // "SkyNet v" followed by four version characters.
    static constexpr char marker[] = "SkyNet v";
    for (std::size_t i = 0; i + sizeof(marker) - 1 <= exe.file_.size(); ++i) {
        if (std::memcmp(exe.file_.data() + i, marker,
                        sizeof(marker) - 1) != 0) {
            continue;
        }
        const std::size_t version_at = i + 8;
        if (version_at + 4 <= exe.file_.size()) {
            exe.version_ = std::string(
                reinterpret_cast<const char*>(exe.file_.data() + version_at),
                4);
        }
        break;
    }
    return exe;
}

int LeExecutable::file_offset_of(std::uint32_t va, int size) const {
    for (const LeObject& object : objects_) {
        // 64-bit sum: a u32 sum wraps and lets a VA near 4 GiB pass.
        if (size >= 0 && va >= object.base_va &&
            static_cast<std::uint64_t>(va - object.base_va) +
                    static_cast<std::uint64_t>(size) <=
                static_cast<std::uint64_t>(object.file_size)) {
            return object.file_offset +
                   static_cast<int>(va - object.base_va);
        }
    }
    return -1;
}

ByteSpan LeExecutable::bytes(std::uint32_t va, int size) const {
    const int offset = file_offset_of(va, size);
    if (offset < 0) {
        throw std::out_of_range("VA is outside the image");
    }
    return ByteSpan{file_.data() + offset,
                    static_cast<std::size_t>(size)};
}

std::uint32_t LeExecutable::u32(std::uint32_t va) const {
    return read_u32(bytes(va, 4), 0);
}

std::int32_t LeExecutable::i32(std::uint32_t va) const {
    return static_cast<std::int32_t>(u32(va));
}

std::uint16_t LeExecutable::u16(std::uint32_t va) const {
    return read_u16(bytes(va, 2), 0);
}

std::string LeExecutable::c_string(std::uint32_t va) const {
    const int offset = file_offset_of(va);
    if (offset < 0) {
        return "";
    }
    const std::size_t available =
        std::min<std::size_t>(256, file_.size() -
                                       static_cast<std::size_t>(offset));
    const auto* text = file_.data() + offset;
    std::size_t length = 0;
    while (length < available && text[length] != 0) {
        ++length;
    }
    return std::string(reinterpret_cast<const char*>(text), length);
}

}  // namespace skynet::formats
