#pragma once

// Port of SkyNet.Game/Mods/MaterialTable.cs: materials.json, what each DOS
// texture record is made of in the enhanced look (Renderer::SetSurface). A
// record's surface is the first of: its Textures entry, the last Patterns entry
// matching "BBB/RRR", its bank's Banks entry, Default, matte.
//
//   { "default": "matte", "banks": { "210": "stone" },
//     "textures": { "230/014": "metal",
//                   "230/015": { "preset": "painted", "roughness": 0.8 } },
//     "patterns": { "23?/1*": "concrete" } }
//
// Tables stack (Over): the shipped one, then each mod's in load order, a later
// entry replacing an earlier one of the same key.

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "retroeng/render/surface.h"
#include "formats/bytes.h"

namespace retroeng {
class JsonItem;
class VirtualFileSystem;
}

namespace skynet::mods {

using retroeng::render::Surface;
using retroeng::render::SurfacePreset;

class MaterialTable {
public:
    /// The file in a mod's root.
    static constexpr const char* file_name = "materials.json";

    /// Every record's surface where nothing else names it; null: not set by
    /// this table.
    std::optional<Surface> default_surface;

    /// Surfaces per bank (TEXTURE.NNN).
    std::map<int, Surface> banks;

    /// Surfaces per record, keyed (bank, record).
    std::map<std::pair<int, int>, Surface> textures;

    /// Globs over "BBB/RRR" ('*' any digits, '?' one), in order: the last match
    /// wins.
    std::vector<std::pair<std::string, Surface>> patterns;

    /// A record's key as the file writes it: "230/014".
    static std::string key(int bank, int record);

    /// What record `record` of bank `bank` is made of.
    Surface resolve(int bank, int record) const;

    /// What a whole bank is made of (the ground's atlas): its entry, else the
    /// default.
    Surface resolve_bank(int bank) const;

    /// This table with `later` over it: its default when it sets one, its banks
    /// and textures replacing these by key, its patterns after these.
    MaterialTable over(const MaterialTable& later) const;

    /// This table with record (`bank`, `record`)'s own entry set to `surface`;
    /// nullopt removes it.
    MaterialTable with_texture(int bank, int record,
                               const std::optional<Surface>& surface) const;

    /// Reads a materials.json (comments and trailing commas allowed).
    /// retroeng::JsonDataException when it does not read: an unknown key or
    /// preset, a bad record key.
    static MaterialTable parse(formats::ByteSpan utf8);

    /// A preset's name in the file (lower case).
    static std::string name_of(SurfacePreset preset);

    /// A preset by its name (any case; "screen" is glass); nullopt when there
    /// is none.
    static std::optional<SurfacePreset> preset_of(std::string_view name);

    /// Whether glob `pattern` ('*' any run, '?' one character) matches all of
    /// `text`.
    static bool matches(std::string_view pattern, std::string_view text);

    /// The table as a materials.json (UTF-8, indented; a surface without tweaks
    /// as its preset's name).
    std::vector<std::uint8_t> to_json(
        const std::optional<std::string>& comment = std::nullopt) const;

private:
    static Surface entry(const retroeng::JsonItem& value);
    static SurfacePreset preset(const retroeng::JsonItem& name);
    static float scale(const retroeng::JsonItem& object, std::string_view key);
};

}  // namespace skynet::mods
