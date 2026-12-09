#pragma once

// Port of SkyNet.Game/Hud/MessageBox.cs: the panel's message window, the
// right-hand recess of PANEL0 where DOS types the mission's hints and
// objectives. A new message word-wraps, clears the box, plays sound 0x51 and
// restarts the typewriter; the typewriter types one character at a time and
// past the box's lines the oldest scrolls off; nothing expires it.

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

#include "gameplay/hud/text_layout.h"

namespace skynet::hud {

class MessageBox {
public:
    static constexpr int wrap_px = 0x62;
    static constexpr int lines_count = 5;

    /// 0x62 through DOS's 640 x 480 scale (FUN_0012ad2e: x * 2).
    static constexpr int hi_res_wrap_px = wrap_px * 2;

    /// The 640 x 480 box: 79 px tall (33 scaled), 12 px a line (FONT0010's 11
    /// + 1).
    static constexpr int hi_res_lines = 6;
    static constexpr float chars_per_second = 30.0f;

    /// The sound a new message plays (FUN_0012fa3d).
    static constexpr int sound_id = 0x51;

    explicit MessageBox(Advance advance);

    /// Raised with sound_id when a message starts with its sound.
    std::function<void(int)> sound_requested;

    /// The wrap width in font pixels (wrap_px or hi_res_wrap_px).
    int wrap_width() const { return wrap_width_; }

    /// The lines the box shows (lines_count or hi_res_lines).
    int line_count() const { return line_count_; }

    /// A new font and box (the art set changed): the current message is
    /// wrapped again and typed to where it was (as far as the new stream
    /// reaches), without the sound.
    void set_layout(Advance advance, int wrap_width, int line_count);

    /// The box's lines, top first (at most line_count()).
    const std::vector<std::string>& text() const { return lines_; }

    /// Every line typed of the message, top first, none scrolled off (the
    /// MODERN HUD's box).
    const std::vector<std::string>& typed() const { return typed_; }

    /// The wrapped stream being typed ("\r\n" breaks).
    const std::string& stream() const { return stream_; }

    bool typing() const { return at_ < stream_.size(); }

    /// A hint (acts 0x1C-0x25, the border-box hint).
    void show_hint(std::string_view text) { start(text, true); }

    /// An objective (acts 0x26-0x2A): DOS shows it only when the text is
    /// longer than 2 characters (0x137fd0). `play_sound` false when the caller
    /// already played 0x51.
    void show_objective(std::string_view text, bool play_sound = true);

    /// A new message: the box clears and the typing starts over.
    void start(std::string_view text, bool play_sound = true);

    /// Empties the box (a level start, FUN_0012f745).
    void clear();

    /// Types what `seconds` are worth; true when the lines changed.
    bool tick(float seconds);

    /// Types the rest at once (tests, screenshots).
    void finish();

private:
    void type(char c);

    Advance advance_;
    std::vector<std::string> lines_;
    std::vector<std::string> typed_;
    std::string text_;
    std::string stream_;
    std::size_t at_ = 0;
    float accumulated_ = 0.0f;
    int wrap_width_ = wrap_px;
    int line_count_ = lines_count;
};

}  // namespace skynet::hud
