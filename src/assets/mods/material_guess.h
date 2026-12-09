#pragma once

// Port of SkyNet.Game/Mods/MaterialGuess.cs: the shipped materials.json's
// first draft (SkyNet --gen-materials): a guess per wall and floor record of
// the game's TEXTURE banks from its DOS colours, then its hand picks on top.
//
//   lit texels (EmissionClassifier) -> screen (green / cyan / blue light):
//                                      glass, else emissive
//   brown, fairly saturated         -> wood
//   grey-blue, smooth, mid-bright   -> metal
//   saturated, smooth               -> painted
//   grey, busy                      -> stone (contrasty) / concrete
//   the rest                        -> matte
//
// Sprites are left out (they are not lit faces). Only what is not matte is
// written.

#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <string_view>
#include <vector>

#include "formats/bytes.h"
#include "formats/game_data.h"
#include "formats/palette.h"
#include "assets/emission_classifier.h"
#include "assets/mods/material_table.h"

namespace skynet::mods {

class MaterialGuess {
public:
    /// A record's colours, sRGB 0-1 over its non-hole texels.
    struct Stats {
        /// Mean luma.
        float brightness = 0.0f;
        /// Luma's standard deviation.
        float contrast = 0.0f;
        /// Mean luma step to the right and down neighbours (fine detail,
        /// noise).
        float busy = 0.0f;
        /// Mean (max - min) / max.
        float saturation = 0.0f;
        /// Mean hue of the saturated texels, degrees (0 red, 120 green,
        /// 240 blue); -1 grey.
        float hue = -1.0f;
        /// Mean blue minus mean red (a cold grey is above 0).
        float blue = 0.0f;
        /// The share of index-0 texels (a cut-out: an object's skin, not a
        /// surface).
        float holes = 0.0f;
    };

    // Thresholds, read off SkyNET's banks by eye (contact sheets per guess).
    // "Rough" is Busy over Brightness: a dark texture's steps are small in
    // absolute terms. SKYNET.COL's panel greys are a little blue; its warm
    // greys (plaster, ceiling tiles, rust) are not metal.
    static constexpr float wood_hue_min = 15.0f;
    static constexpr float wood_hue_max = 50.0f;
    static constexpr float wood_saturation_min = 0.3f;
    static constexpr float wood_saturation_max = 0.7f;
    static constexpr float wood_brightness_max = 0.5f;
    static constexpr float grey_max = 0.2f;
    static constexpr float metal_rough_max = 0.07f;
    static constexpr float metal_contrast_min = 0.05f;
    static constexpr float metal_brightness_min = 0.3f;
    static constexpr float metal_brightness_max = 0.8f;
    static constexpr float metal_blue_min = 0.02f;
    static constexpr float paint_saturation_min = 0.45f;
    static constexpr float paint_rough_max = 0.1f;
    static constexpr float paint_contrast_min = 0.05f;
    static constexpr float stone_saturation_max = 0.2f;
    static constexpr float stone_rough_min = 0.11f;
    static constexpr float stone_contrast_min = 0.08f;
    static constexpr float concrete_rough_min = 0.07f;
    static constexpr float lamp_fraction_max = 0.12f;
    static constexpr float lamp_saturation_max = 0.4f;
    static constexpr float lamp_record_saturation_max = 0.25f;
    static constexpr float lamp_record_brightness_max = 0.45f;
    static constexpr float cut_out_min = 0.15f;
    static constexpr float screen_hue_min = 90.0f;
    static constexpr float screen_hue_max = 260.0f;
    static constexpr float screen_saturation_min = 0.35f;
    static constexpr float saturated_texel = 0.15f;
    static constexpr float dark_floor = 0.05f;

    /// SkyNET's records whose guess is wrong or that the guess cannot tell,
    /// picked by eye ("BBB/RRR" to a preset).
    static const std::map<std::string, SurfacePreset>& hand_picks();

    /// Future Shock's hand picks: its banks share SkyNET's numbers but not
    /// their pictures.
    static const std::map<std::string, SurfacePreset>& future_shock_picks();

    /// The hand picks of `game`'s data.
    static const std::map<std::string, SurfacePreset>& picks_of(
        formats::GameKind game);

    /// A record's Stats (its first frame), through `palette`.
    static Stats measure(formats::ByteSpan pixels, int width, int height,
                         const formats::Palette& palette);

    /// The preset a record's colours suggest; `emission` its lamp test.
    static SurfacePreset guess(const Stats& stats,
                               const EmissionResult& emission);

    /// The table for every wall and floor record of `data`'s banks: the
    /// guesses that are not matte, then the game's hand picks. `report` gets
    /// one line per record ("BBB/RRR preset stats").
    static MaterialTable generate(
        const formats::GameData& data,
        const std::function<void(const std::string&)>& report = {});

private:
    /// Mean |step| of luma to the right and downwards, over pairs of non-hole
    /// texels.
    static float busy(const std::vector<float>& luma, int width, int height);

    static float hue_of(float r, float g, float b);

    /// The TEXTURE.NNN banks in the data folder, in number order.
    static std::vector<int> banks(const formats::GameData& data);
};

}  // namespace skynet::mods
