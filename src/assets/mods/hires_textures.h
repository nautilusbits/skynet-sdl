#pragma once

// Port of SkyNet.Game/Mods/HiresTextures.cs: the hi-res texture mod made in the
// game (OPTIONS -> MODS -> GENERATE HI-RES TEXTURES), as
// tools/upscale/upscale.py run --method esrgan-x4plus makes it
// (docs/hires-textures.md). Every TEXTURE.NNN record goes through
// TexturePipeline (holes filled, padded by 8, wrapped for walls and edge-copied
// for sprites), all frames through the upscaler in one batch, then cropped,
// alpha = the index-0 mask by nearest and the holes' RGB = palette index 31.
// Written as mods/hires-esrgan-x4plus/textures/TEXTURE.NNN/RRR.png plus
// upscale-stats.json (as the tool writes) and a mod.json for the MODS screen.
// Every record but a sprite also gets its relief maps (write_relief).

#include <atomic>
#include <cstdint>
#include <functional>
#include <optional>
#include <stdexcept>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "retroeng/platform/png_image.h"
#include "formats/bytes.h"
#include "formats/game_data.h"
#include "formats/texture_stack.h"
#include "assets/upscale/texture_pipeline.h"

namespace skynet::mods {

/// The upscaler's install or run failed (not cancelled): `reason()` says how.
class UpscaleFailed : public std::runtime_error {
public:
    explicit UpscaleFailed(const retroeng::platform::ToolOutcome& outcome)
        : std::runtime_error(outcome.text), reason_(outcome.error) {}

    retroeng::platform::ToolError reason() const { return reason_; }

private:
    retroeng::platform::ToolError reason_;
};

class HiresTextures {
public:
    static constexpr const char* method = "esrgan-x4plus";
    static constexpr const char* mod_name = "hires-esrgan-x4plus";
    static constexpr const char* licence = "BSD-3-Clause (Real-ESRGAN)";
    /// HAZE.000 row 0: what index 0 becomes on an opaque surface.
    static constexpr int haze_index = 31;

    /// The relief maps' suffixes beside a record's texture: "RRR_n.png" and
    /// "RRR_r.png".
    static constexpr const char* normal_suffix = "_n";
    static constexpr const char* roughness_suffix = "_r";

    /// Phase ("PREPARING", "UPSCALING", "WRITING"), the count done and the
    /// count in all.
    using Progress =
        std::function<void(std::string_view phase, int done, int all)>;

    /// The record with its RGBA (width*factor x height*factor*frames, frames
    /// stacked downwards), from several threads.
    using Sink = std::function<void(const formats::TextureStackRecord&,
                                    const std::vector<std::uint8_t>&)>;

    /// Every record of the data's TEXTURE banks (`banks`: only those).
    static std::vector<formats::TextureStackRecord> records(
        const formats::GameData& data, const std::set<int>* banks = nullptr);

    /// The records upscaled: `sink` gets each record with its RGBA, from
    /// several threads. Returns the number of frames.
    static int upscale(const std::vector<formats::TextureStackRecord>& records,
                       formats::ByteSpan palette_rgb,
                       retroeng::platform::ImageUpscaler& upscaler,
                       const Sink& sink,
                       const Progress& progress,
                       const std::atomic<bool>* cancel);

    /// The mod made from `data` into mods_dir/mod_name: written into
    /// work_dir/mod first and moved over only when complete (a cancelled or
    /// failed run leaves the mod as it was). Files of banks left out stay.
    static void generate(const formats::GameData& data,
                         const std::string& mods_dir,
                         const std::string& work_dir,
                         retroeng::platform::ImageUpscaler& upscaler,
                         const std::set<int>* banks, const Progress& progress,
                         const std::atomic<bool>* cancel);

    /// A record's relief maps beside its HD texture at `path`:
    /// "RRR_n.png" (the normal, RGB) and "RRR_r.png" (the roughness, grey).
    /// Returns their bytes.
    static std::int64_t write_relief(const std::string& path, int width,
                                     int height, int frames, int factor,
                                     formats::ByteSpan rgba);

    /// The relief maps (re)made for the HD textures of an existing mod folder
    /// from its own PNGs (`decode`: straight RGBA8), without upscaling again
    /// (the hidden --gen-relief): every record of the data's banks but
    /// sprites. Returns the records done.
    static int generate_relief(
        const formats::GameData& data, const std::string& mod_dir,
        const std::function<
            std::optional<retroeng::platform::RgbaImage>(
                const std::vector<std::uint8_t>&)>& decode);

    /// "textures/TEXTURE.NNN/RRR.png", the layout the loader reads.
    static std::string relative_path(int bank, int record);
};

}  // namespace skynet::mods
