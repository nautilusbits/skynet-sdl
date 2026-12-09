#pragma once

// Port of SkyNet.Game/TextureStore.cs: TEXTURE.NNN banks parsed once each, and
// their records made into index textures once each (per opacity). Sprites keep
// index 0 transparent; opaque surfaces (models) have it drawn as the haze
// colour, which is what HAZE.000 makes of index 0 on every row, so the result
// through the table is the same as DOS's. A record with several frames comes
// with every frame, each centred in the largest frame's box.
//
// Without a renderer (the map baker) nothing is uploaded: each texture gets a
// stand-in handle (index = its place in created() + 1) with the record's real
// size and frames.
//
// The mods' HD textures and materials are two hooks the Mods module fills in;
// with them empty the store uses the DOS pixels and matte materials.

#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <unordered_map>
#include <vector>

#include "retroeng/render/handles.h"
#include "retroeng/render/surface.h"
#include "formats/texture_bank.h"

namespace retroeng::render {
class Renderer;
}

namespace skynet::formats {
class GameData;
}

namespace skynet {

using retroeng::render::Surface;
using retroeng::render::TextureHandle;

/// A TEXTURE.NNN record on the GPU: its index texture and the record's own size
/// (the divisor of a model face's texel coordinates). An animated record (a
/// sprite-layout record with several frames, descriptor +20) holds its frames
/// stacked downwards, each width x height, shown ms_per_frame ms each.
struct GpuTexture {
    TextureHandle handle;
    int width = 0;
    int height = 0;
    int frames = 1;
    int ms_per_frame = 0;

    /// The Godot port's rate for a record that says none (level_loader.gd
    /// SPRITE_ANIM_FPS 12).
    static constexpr int fallback_ms_per_frame = 1000 / 12;

    bool animated() const { return frames > 1; }

    /// The frame shown at `ms` on the free-running clock, started `phase`
    /// frames in (DOS: clock / ms % frames, FUN_00149e00).
    int frame_at(std::int64_t ms, int phase = 0) const {
        if (frames <= 1) {
            return 0;
        }
        const int per = ms_per_frame > 0 ? ms_per_frame : fallback_ms_per_frame;
        return static_cast<int>((ms / per + phase) % frames);
    }
};

/// A TEXTURE.NNN record as a texture: bank, record and whether index 0 is drawn
/// opaque.
struct TextureRef {
    int bank = 0;
    int record = 0;
    bool opaque = false;

    bool operator==(const TextureRef& other) const {
        return bank == other.bank && record == other.record &&
               opaque == other.opaque;
    }
    bool operator!=(const TextureRef& other) const { return !(*this == other); }
};

/// Whether a store swaps in the mods' HD textures: their colours are baked
/// from the game palette, so a screen drawn in another palette (TACTICAL:
/// BRIEF.COL, #33) keeps the DOS records.
enum class HdArt {
    Mods,
    DosOnly,
};

class TextureStore {
public:
    /// A decoded HD texture: RGBA8, premultiplied, the frames stacked
    /// downwards, with its relief layer (lit faces only) when the mod has one.
    struct HdImage {
        int width = 0;
        int height = 0;
        std::vector<std::uint8_t> rgba;
        std::optional<std::vector<std::uint8_t>> relief;
    };

    /// The mods' HD texture for a record, nullopt when it has none (or it
    /// does not scale the record's size). `width` is the record's own
    /// (record_width()), so a decode can shrink the image by DETAIL.
    using HdImageFn = std::function<std::optional<HdImage>(
        int bank, int record, bool opaque, int width)>;
    /// The enhanced look's material of a record's texture (Mods.Materials);
    /// empty: matte.
    using MaterialFn = std::function<Surface(int bank, int record)>;
    /// The material of a whole bank (the ground's atlas); empty: matte.
    using BankMaterialFn = std::function<Surface(int bank)>;

    /// `renderer` may be null (the map baker); the data must outlive the store.
    TextureStore(retroeng::render::Renderer* renderer,
                 const formats::GameData& data, HdArt art = HdArt::Mods);

    TextureStore(const TextureStore&) = delete;
    TextureStore& operator=(const TextureStore&) = delete;

    /// The mods' HD textures; set by the Mods module, empty without mods.
    HdImageFn hd_image;
    /// The mods' materials; set by the Mods module, empty: matte.
    MaterialFn material_of_record;
    BankMaterialFn material_of_bank;

    /// A bank, parsed once; null when the file is missing or does not parse.
    const formats::TextureBank* bank(int bank);

    /// A bank's record (the index clamped to the bank, as the Godot port's
    /// provider does); null when the bank is missing or the record empty.
    const formats::TextureRecord* record(int bank, int record);

    /// The width get() gives a record's texture (an animated record's widest
    /// frame): what its HD texture must be a whole multiple of. 0: no record.
    int record_width(int bank, int record);

    /// The record as an index texture (every frame of an animated one); nullopt
    /// when there is none.
    std::optional<GpuTexture> get(int bank, int record, bool opaque);

    /// A record's HD texture from the enabled mods (textures/TEXTURE.NNN/RRR.png),
    /// when there is one whose width is a whole multiple of the record's
    /// `width` and whose height a multiple of `height` at that scale (an
    /// animated record's frames stacked downwards). Counts it in hd_count().
    std::optional<HdImage> hd_image_for(int bank, int record, bool opaque,
                                        int width, int height);

    /// Gives `handle` (a texture of a whole bank: the ground's atlas) the
    /// bank's material, now and at every apply_surfaces().
    void track_bank_surface(TextureHandle handle, int bank);

    /// Sets every texture made its material again (the materials changed: an
    /// editor's edit).
    void apply_surfaces();

    /// HD textures loaded so far.
    int hd_count() const { return hd_count_; }

    /// The textures made so far, in the order they were made (the GPU's handle
    /// order).
    const std::vector<TextureRef>& created() const { return created_; }

    /// The TEXTURE.NNN banks read so far (present or not).
    std::vector<int> banks_read() const;

    /// Without a renderer: the texture a stand-in handle names.
    const TextureRef& ref_of(TextureHandle handle) const;

    /// Index 0 (discarded by the palette look) drawn as the haze colour
    /// instead.
    static void opaque_zero(std::uint8_t* pixels, std::size_t size);
    static void opaque_zero(std::vector<std::uint8_t>& pixels) {
        opaque_zero(pixels.data(), pixels.size());
    }

    int texture_count() const { return static_cast<int>(textures_.size()); }

private:
    struct Key {
        int bank = 0;
        int record = 0;
        bool opaque = false;

        bool operator<(const Key& other) const {
            if (bank != other.bank) return bank < other.bank;
            if (record != other.record) return record < other.record;
            return opaque < other.opaque;
        }
    };

    /// TEXTURE.NNN's bytes, read once; null when absent.
    const std::optional<std::vector<std::uint8_t>>& bank_bytes(int bank);
    /// Every decodable frame of a record (the index clamped as in record()).
    std::vector<formats::TextureRecord> frames(int bank, int record);
    TextureHandle upload(int width, int height,
                         const std::vector<std::uint8_t>& pixels);
    void apply_surface(int bank, int record, TextureHandle handle);
    void apply_bank_surface(TextureHandle handle, int bank);

    retroeng::render::Renderer* renderer_ = nullptr;
    HdArt art_ = HdArt::Mods;
    const formats::GameData* data_ = nullptr;
    std::vector<TextureRef> created_;
    std::map<int, std::optional<formats::TextureBank>> banks_;
    std::map<int, std::optional<std::vector<std::uint8_t>>> bank_bytes_;
    std::map<Key, std::optional<GpuTexture>> textures_;
    /// Whole-bank textures (track_bank_surface) and their bank.
    std::unordered_map<TextureHandle, int> bank_textures_;
    int hd_count_ = 0;
};

}  // namespace skynet
