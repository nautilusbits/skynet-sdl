#pragma once

// Port of SkyNet.Game/Hud/HudFont.cs: an XnGine FONT00NN.FNT as an engine
// BitmapFont. Every codepoint of the table (0x21..0x110) with a width is a
// glyph, an empty lower-case slot drawn with its capital, a glyph advancing
// its width + 1 and a space the em width.

#include <optional>
#include <string>
#include <string_view>

#include "retroeng/render/bitmap_font.h"
#include "formats/fnt_font.h"

namespace skynet::formats {
class GameData;
}

namespace skynet::hud {

/// The HUD's font number: the counts, the message box and the status lines
/// (FONT0004).
inline constexpr int hud_text = 4;

/// FONT00NN.FNT for font number `font` (SKYNET.EXE loads 0..11 through
/// "????.fnt" at start-up).
std::string font_file_name(int font);

/// The font DOS's 640 x 480 HUD draws for `font`: in /g (flag 0x20000 of
/// [0x30a50]) FUN_0012ad00 looks the number up in the dword table at 0x4d000
/// ({8, 9, 0, 0, 10, 0, 0, 11}, 0 = keep), so 0 -> 8, 1 -> 9, 4 -> 10,
/// 7 -> 11.
int hi_res_font(int font);

/// DOS text (one byte a glyph, the FNT's codepoint) as the UTF-8 the engine
/// font decodes: byte 0x8F becomes U+008F. A localized FNT keeps its letters
/// at those bytes (e.g. CP866 Cyrillic).
std::string dos_utf8(std::string_view dos);

/// Where a string drawn in an FNT font comes from.
enum class TextOrigin {
    /// DOS data (PRS, briefings, game tables): one byte a glyph.
    dos,
    /// Already UTF-8: our own files, settings, mods, the network, typed text.
    utf8,
};

/// `text` as the UTF-8 the engine font decodes: DOS text through dos_utf8,
/// UTF-8 as it is. Bytes alone cannot tell: CP866 "sam" (E1 A0 AC) is valid
/// UTF-8.
std::string font_text(std::string_view text, TextOrigin origin);

/// Pixels DOS byte `c` advances in `font`: byte 0xC0 is glyph 0xC0, never a
/// negative char (a Windows-1251 'А' of a localized FNT).
int dos_advance(const retroeng::render::BitmapFont& font, char c);

/// A parsed FNT as a BitmapFont.
retroeng::render::BitmapFont from_fnt(const formats::FntFont& fnt);

/// A loose FONT00NN.FNT from the data (SkyNET's copy in Future Shock); nullopt
/// when absent.
std::optional<retroeng::render::BitmapFont> load_font(
    const formats::GameData& data, std::string_view name);

}  // namespace skynet::hud
