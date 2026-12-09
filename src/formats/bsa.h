#pragma once

// Port of SkyNet.Formats/Bsa.cs: the XnGine CTPAX-X archives, their per-game
// keys and the entry decryption.

#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#include "retroeng/core/file_io.h"
#include "formats/bytes.h"

namespace skynet::formats {

/// The archive key set (CTPAX-X variant). The numbers match the Godot port and
/// unfsnbsa.
enum class BsaVariant {
    FutureShockDemo = 0,
    FutureShockFull = 1,
    SkyNetFull = 2,
    /// Installer archives; no passphrase, never decrypted.
    Installer = 3,
};

/// One table-of-contents entry. `offset` is absolute in the file.
struct BsaEntry {
    static constexpr std::uint8_t flag_encrypted = 0x01;

    std::string name;
    std::uint8_t flags = 0;
    std::uint32_t size = 0;
    std::int64_t offset = 0;

    bool encrypted() const { return (flags & flag_encrypted) != 0; }
};

/// The per-game archive keys: a 21-byte key derived from a passphrase by 28
/// rounds of base-62 accumulation, and the byte-wise subtraction that decrypts
/// an entry.
class BsaKey {
public:
    static constexpr int length = 21;

    /// The 21-byte key of a passphrase. a-z map to 0..25, 0-9 to 26..35, A-Y to
    /// 36..60 ('Z' is not a digit). Empty when the passphrase is empty or holds
    /// any other character.
    static std::vector<std::uint8_t> derive(std::string_view passphrase);

    /// The key of a variant; empty for installer or an unknown value.
    static std::vector<std::uint8_t> of(BsaVariant variant);

    /// Decrypts in place: data[i] -= key[i % 21] (mod 256). Throws
    /// std::invalid_argument unless the key is 21 bytes.
    static void decrypt(std::vector<std::uint8_t>& data,
                        const std::vector<std::uint8_t>& key);
};

/// A BSA archive (XnGine, CTPAX-X layout): u16 entry count, the entries' data
/// back to back from offset 2, and an 18-byte-per-entry table of contents at the
/// end of the file (char name[13], u8 flags, u32 size). There is no offset
/// field; entry i starts at 2 + the sum of the sizes before it.
///
/// An entry whose data would run past the end of the file, or whose name is not
/// a plain DOS name, is left out of entries() (the running offset still advances
/// past it). Names match case-insensitively and the first of a duplicated name
/// wins. Reads are serialised; one archive may be shared between threads.
class BsaArchive {
public:
    static constexpr int name_length = 13;
    static constexpr int entry_size = 18;
    static constexpr int max_entries = 50000;

    /// Opens a file and reads its table of contents. Throws std::runtime_error
    /// on a missing file or a bad header.
    static std::unique_ptr<BsaArchive> open(const std::string& path,
                                            BsaVariant variant);

    /// Reads the table of contents of a seekable file handle.
    static std::unique_ptr<BsaArchive> open(
        std::shared_ptr<retroeng::FileHandle> stream, BsaVariant variant);

    /// Parses `count` TOC entries against a file of `file_size` bytes.
    static std::pair<std::vector<BsaEntry>, int> parse_toc(ByteSpan toc,
                                                           int count,
                                                           std::int64_t file_size);

    /// A plain DOS name: letters, digits, '_', '.' and '-', where '.' and '-'
    /// may neither open the name nor follow a '.'.
    static bool name_is_safe(ByteSpan name);

    BsaVariant variant() const { return variant_; }
    const std::vector<BsaEntry>& entries() const { return entries_; }
    /// Entries the table listed but that were left out (bad name, or data past
    /// the end).
    int dropped_entries() const { return dropped_; }

    std::optional<BsaEntry> find(std::string_view name) const;
    bool contains(std::string_view name) const { return find(name).has_value(); }

    /// The entry's bytes, decrypted when flagged; nullopt when the name is
    /// absent or the entry is empty.
    std::optional<std::vector<std::uint8_t>> read(std::string_view name) const;

    /// The entry's bytes, decrypted when flagged; nullopt for an empty entry.
    std::optional<std::vector<std::uint8_t>> read(const BsaEntry& entry) const;

private:
    BsaArchive(std::shared_ptr<retroeng::FileHandle> stream,
               BsaVariant variant, std::vector<BsaEntry> entries, int dropped);

    std::shared_ptr<retroeng::FileHandle> stream_;
    BsaVariant variant_;
    std::vector<BsaEntry> entries_;
    int dropped_ = 0;
    std::unordered_map<std::string, std::size_t> by_name_;
    mutable std::mutex read_gate_;
};

}  // namespace skynet::formats
