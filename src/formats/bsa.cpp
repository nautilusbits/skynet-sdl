#include "formats/bsa.h"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <mutex>
#include <stdexcept>

namespace skynet::formats {
namespace {

const char* const passphrases[] = {
    "d1mOforVIrring",   // Future Shock demo
    "moRt1nErDej7lig",  // Future Shock full
    "kaJogANDrea",      // SkyNET
    "",                 // installer (not used)
};

std::string lower(std::string_view text) {
    std::string out(text);
    for (char& c : out) {
        c = static_cast<char>(
            std::tolower(static_cast<unsigned char>(c)));
    }
    return out;
}

}  // namespace

std::vector<std::uint8_t> BsaKey::derive(std::string_view passphrase) {
    if (passphrase.empty()) {
        return {};
    }

    std::vector<std::uint8_t> digits(passphrase.size());
    for (std::size_t i = 0; i < passphrase.size(); ++i) {
        const char c = passphrase[i];
        if (c >= 'a' && c <= 'z') {
            digits[i] = static_cast<std::uint8_t>(c - 'a');
        } else if (c >= '0' && c <= '9') {
            digits[i] = static_cast<std::uint8_t>(c - '0' + 26);
        } else if (c >= 'A' && c <= 'Y') {
            digits[i] = static_cast<std::uint8_t>(c - 'A' + 36);
        } else {
            return {};
        }
    }

    std::vector<std::uint8_t> key(length);
    for (int r = 0; r < 28; ++r) {
        int carry = digits[static_cast<std::size_t>(r) % digits.size()];
        for (int i = 0; i < length; ++i) {
            const int v = key[static_cast<std::size_t>(i)] * 62 + carry;
            key[static_cast<std::size_t>(i)] = static_cast<std::uint8_t>(v);
            carry = v >> 8;
        }
    }
    return key;
}

std::vector<std::uint8_t> BsaKey::of(BsaVariant variant) {
    const int v = static_cast<int>(variant);
    if (v < 0 || v >= 4) {
        return {};
    }
    return derive(passphrases[v]);
}

void BsaKey::decrypt(std::vector<std::uint8_t>& data,
                     const std::vector<std::uint8_t>& key) {
    if (key.size() != static_cast<std::size_t>(length)) {
        throw std::invalid_argument("key must be 21 bytes");
    }
    for (std::size_t i = 0; i < data.size(); ++i) {
        data[i] = static_cast<std::uint8_t>(data[i] -
                                            key[i % static_cast<std::size_t>(length)]);
    }
}

std::unique_ptr<BsaArchive> BsaArchive::open(const std::string& path,
                                             BsaVariant variant) {
    std::shared_ptr<retroeng::FileHandle> stream;
    try {
        stream = retroeng::FileHandle::open_read(path);
    } catch (const std::exception& error) {
        throw std::runtime_error(std::string("BSA open failed: ") + error.what());
    }
    return open(std::move(stream), variant);
}

std::unique_ptr<BsaArchive> BsaArchive::open(
    std::shared_ptr<retroeng::FileHandle> stream, BsaVariant variant) {
    if (!stream) {
        throw std::invalid_argument("BSA stream is null");
    }

    const std::int64_t file_size = stream->size();
    if (file_size < 2) {
        throw std::runtime_error("BSA too small");
    }

    std::uint8_t header[2] = {0, 0};
    stream->read_at(0, header, sizeof(header));
    const int count = read_u16(ByteSpan{header, sizeof(header)}, 0);
    if (count <= 0 || count > max_entries) {
        throw std::runtime_error("BSA bad entry count " + std::to_string(count));
    }

    const std::int64_t toc_bytes = static_cast<std::int64_t>(count) * entry_size;
    if (toc_bytes + 2 > file_size) {
        throw std::runtime_error("BSA table of contents overflows the file");
    }

    std::vector<std::uint8_t> toc(static_cast<std::size_t>(toc_bytes));
    stream->read_at(file_size - toc_bytes, toc.data(), toc.size());
    auto [entries, dropped] = parse_toc(ByteSpan{toc}, count, file_size);
    return std::unique_ptr<BsaArchive>(
        new BsaArchive(std::move(stream), variant, std::move(entries), dropped));
}

std::pair<std::vector<BsaEntry>, int> BsaArchive::parse_toc(ByteSpan toc,
                                                            int count,
                                                            std::int64_t file_size) {
    std::vector<BsaEntry> entries;
    entries.reserve(static_cast<std::size_t>(count));
    int dropped = 0;
    std::int64_t cursor = 2;

    for (int i = 0; i < count; ++i) {
        const ByteSpan rec =
            toc.slice(static_cast<std::size_t>(i) * entry_size, entry_size);
        const std::uint32_t size = read_u32(rec, name_length + 1);
        const std::int64_t offset = cursor;
        cursor += size;

        ByteSpan name_bytes = rec.slice(0, name_length);
        std::size_t nul = 0;
        while (nul < name_bytes.size && name_bytes[nul] != 0) {
            ++nul;
        }
        name_bytes = name_bytes.slice(0, nul);

        if (offset + size > file_size || !name_is_safe(name_bytes)) {
            ++dropped;
            continue;
        }

        BsaEntry entry;
        entry.name.assign(reinterpret_cast<const char*>(name_bytes.data),
                          name_bytes.size);
        entry.flags = rec[name_length];
        entry.size = size;
        entry.offset = offset;
        entries.push_back(std::move(entry));
    }

    return {std::move(entries), dropped};
}

bool BsaArchive::name_is_safe(ByteSpan name) {
    if (name.size == 0) {
        return false;
    }
    std::uint8_t prev = static_cast<std::uint8_t>('.');
    for (std::size_t i = 0; i < name.size; ++i) {
        const std::uint8_t c = name[i];
        const bool ok = (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') ||
                        (c >= 'a' && c <= 'z') || c == '_' ||
                        (prev != '.' && (c == '.' || c == '-'));
        if (!ok) {
            return false;
        }
        prev = c;
    }
    return true;
}

BsaArchive::BsaArchive(std::shared_ptr<retroeng::FileHandle> stream,
                       BsaVariant variant, std::vector<BsaEntry> entries,
                       int dropped)
    : stream_(std::move(stream)),
      variant_(variant),
      entries_(std::move(entries)),
      dropped_(dropped) {
    for (std::size_t i = 0; i < entries_.size(); ++i) {
        by_name_.emplace(lower(entries_[i].name), i);
    }
}

std::optional<BsaEntry> BsaArchive::find(std::string_view name) const {
    const auto found = by_name_.find(lower(name));
    if (found == by_name_.end()) {
        return std::nullopt;
    }
    return entries_[found->second];
}

std::optional<std::vector<std::uint8_t>> BsaArchive::read(
    std::string_view name) const {
    const std::optional<BsaEntry> entry = find(name);
    return entry ? read(*entry) : std::nullopt;
}

std::optional<std::vector<std::uint8_t>> BsaArchive::read(
    const BsaEntry& entry) const {
    if (entry.size == 0) {
        return std::nullopt;
    }

    std::vector<std::uint8_t> data(entry.size);
    {
        const std::lock_guard<std::mutex> lock(read_gate_);
        const std::size_t read =
            stream_->read_at(entry.offset, data.data(), data.size());
        if (read != data.size()) {
            throw std::runtime_error("BSA entry " + entry.name +
                                     " is shorter than its table entry");
        }
    }

    if (entry.encrypted()) {
        const std::vector<std::uint8_t> key = BsaKey::of(variant_);
        if (key.empty()) {
            throw std::runtime_error(
                "BSA entry " + entry.name + " is encrypted but the variant "
                "has no key");
        }
        BsaKey::decrypt(data, key);
    }
    return data;
}

}  // namespace skynet::formats
