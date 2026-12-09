#pragma once

// Port of SkyNet.Formats/TextureBank.cs: a TEXTURE.NNN bank, its wall and
// sprite pixel layouts, and the flat-colour banks of TEXTURE.000/001.

#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "formats/bytes.h"

namespace skynet::formats {

/// One decoded texture: width x height palette indices, row-major. A record
/// that failed to decode is kept as an empty placeholder (0 x 0) so later
/// records keep their index.
struct TextureRecord {
    int width = 0;
    int height = 0;
    /// width * height palette indices. Index 0 is transparent for sprites.
    std::vector<std::uint8_t> pixels;
    /// Descriptor +20: frame count; > 1 is the only "animated" flag. 0 for flat
    /// colours / placeholders.
    int depth = 0;
    /// Descriptor +22: milliseconds per frame.
    int ms_per_frame = 0;
    /// Outer record byte +1: the palette index of a flat colour, and for a
    /// texture the one colour DOS's flat face mode fills it with (SKYNET.EXE
    /// v1.01 FUN_00150000; 0 in many records).
    int colour = 0;

    bool is_empty() const { return pixels.empty(); }
};

/// A TEXTURE.NNN bank: u16 record count, char[16] name, then a 20-byte outer
/// record per texture whose u32 at +2 (file offset 28 + 20*r) is the offset of
/// a 28-byte descriptor. Two pixel layouts, chosen by the descriptor's row gap:
/// wall rows at stride width + row_gap, or a sprite frame table with
/// transparency-run rows. Flat-colour banks have descriptor offset 0 and keep
/// the palette index in the record's byte +1 (file offset ro - 1).
class TextureBank {
public:
    /// TEXTURE.000/001 hold 128 records each, so the cap must be at least that.
    static constexpr int max_records = 256;
    static constexpr int max_file_pixels = 16 * 1024 * 1024;
    static constexpr int max_sprite_frames = 256;
    static constexpr int max_frames_pixels = 16 * 1024 * 1024;
    static constexpr int min_file_size = 28 + 20 + 28;

    /// Parses a bank; nullopt when the file is too small or the count is 0 or
    /// above 256.
    static std::optional<TextureBank> parse(ByteSpan bytes);

    /// Every frame of a sprite-layout record (explosion banks keep a whole cel
    /// animation in record 0). A wall-layout record gives its single image.
    static std::vector<TextureRecord> parse_record_frames(ByteSpan bytes,
                                                          int record_id);

    /// Transparency-run rows: per row, (u8 transparent_run, u8 opaque_run,
    /// opaque_run literal bytes) until width columns are covered. Nullopt on a
    /// source under-run.
    static std::optional<std::vector<std::uint8_t>> decode_sparse_rows(
        ByteSpan src, int width, int height);

    const std::string& name() const { return name_; }
    const std::vector<TextureRecord>& records() const { return records_; }

private:
    static std::optional<TextureRecord> parse_record(ByteSpan bytes, int ro);

    /// Decodes a sprite frame occupying [start, end): u16 width, u16 height,
    /// then either uncompressed rows or transparency-run rows.
    static std::optional<std::vector<std::uint8_t>> decode_frame(
        ByteSpan bytes, std::int64_t start, std::int64_t end, int& width,
        int& height);

    TextureBank(std::string name, std::vector<TextureRecord> records)
        : name_(std::move(name)), records_(std::move(records)) {}

    std::string name_;
    std::vector<TextureRecord> records_;
};

}  // namespace skynet::formats
