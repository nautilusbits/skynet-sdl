#pragma once

// Port of SkyNet.Formats/TextureStack.cs: the TEXTURE.NNN records as one image
// each, the way the game uploads them and the hi-res tools read them. An
// animated record has its frames stacked downwards, each centred in the
// largest frame's box. Flat-colour records (1 x 1) and empty ones are left out.

#include <cstdint>
#include <vector>

#include "formats/bytes.h"
#include "formats/texture_bank.h"

namespace skynet::formats {

/// One record: frame size, frame count, the stacked palette indices, the
/// record's frame time and whether it is a sprite (layout B) rather than a
/// wall (layout A).
struct TextureStackRecord {
    int bank = 0;
    int index = 0;
    int width = 0;
    int height = 0;
    int frames = 0;
    std::vector<std::uint8_t> pixels;
    int ms_per_frame = 0;
    bool sprite = false;

    /// Index 0 (a hole) occurs.
    bool holes() const;
};

/// One record's stacked frames.
struct TextureStacked {
    int width = 0;
    int height = 0;
    int frames = 0;
    std::vector<std::uint8_t> pixels;
};

class TextureStack {
public:
    static constexpr int max_bank = 999;

    /// Every record of one bank file's bytes, in record order.
    static std::vector<TextureStackRecord> records(int bank, ByteSpan bytes);

    /// The record's frames stacked downwards in the largest frame's box (one
    /// frame: as is).
    static TextureStacked stacked(ByteSpan bytes, int record,
                                  const TextureRecord& rec);

    /// Layout B (row gap 0, not a 256-wide wall): a sprite.
    static bool is_sprite(ByteSpan bytes, int record,
                          const TextureRecord& rec);
};

}  // namespace skynet::formats
