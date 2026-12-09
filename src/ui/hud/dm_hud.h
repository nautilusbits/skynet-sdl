#pragma once

// Port of SkyNet.Game/Net/DmHud.cs: the deathmatch's read-outs over the view
// (step 5; dm_game.gd's HUD layer, laid out the way the campaign's HUD text
// is): the hit flash; FRAGS, RANK and the round's clock at the top right, one
// to a status line's row; the centre line; the chat log and the line being
// typed at the bottom left above the panel; the scoreboard (TAB held) and the
// end-of-round screen (the reason, the board, ENTER for the host's new round).
// The kill feed is DOS's: the top-left status lines (DmNetLines).
//
// A TERMINATOR sees through DOS's machine vision (SKYNET.EXE v1.01 FUN_00132b00
// and 0x134a39): every other player 50 to 2500 units away whose point falls in
// the view is marked with the name and the range, through walls, and the whole
// screen goes through SKYNTTRM.COL (and under BALANCED CLASSES it runs at 0.9
// of the pace, DmProtocol::speed_factor). A HUMAN with the motion detector in
// hand sees DOS's plot on the scanner's own screen instead (FUN_0011ff00,
// MotionDetector::scan).
//
// Text is the HUD's own (DosHud::text_font()) at the status lines' scale and in
// their palette colours: FONT0004 on DOS's 320 x 200 grid, or in the hi-res set
// FONT0010 on the 640 x 480 grid, never a size of its own.

#include <array>
#include <cstddef>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "retroeng/core/math.h"
#include "retroeng/render/handles.h"
#include "retroeng/render/rectangle.h"
#include "ui/hud/dos_hud.h"
#include "net/dm_state.h"
#include "net/motion_detector.h"

namespace retroeng::render {
class BitmapFont;
class Renderer;
}  // namespace retroeng::render

namespace skynet::net {
class DmGame;
}  // namespace skynet::net

namespace skynet::hud {

using retroeng::Vec2;
using retroeng::Vec3;
using retroeng::Vec4;
using retroeng::render::RectF;

/// A scoreboard row as caught for a frame (DmPlayer).
struct DmRow {
    int id = 0;
    std::string name;
    int frags = 0;
    int deaths = 0;
    int points = 0;
    bool bot = false;
};

/// A chat line as caught for a frame (DmGame's Line, without its expiry).
struct DmChatLine {
    std::string text;
    Vec4 colour;
};

/// The board's box, its column lefts and its first row's top (screen pixels).
struct BoardLayout {
    RectF box;
    std::array<float, 5> columns{};
    float top = 0.0f;
};

/// The round end's three lines (top-centre points, screen pixels) and the key
/// line's text.
struct RoundEndLayout {
    Vec2 reason;
    std::string key;
    Vec2 key_at;
    Vec2 menu_at;
};

/// Where DmHud puts its text, in screen pixels, on the campaign HUD's grid:
/// `pixel` screen pixels per font pixel (the status lines' scale,
/// DosHud::text_scale) and `dos` per DOS 320 x 200 pixel (the font's pixel
/// times its grid: 2 on the hi-res 640 x 480 grid, as FUN_0012ad2e doubles
/// DOS's positions). The banner font (the centre line, the round's end) is
/// drawn at one DOS pixel a font pixel, as the campaign's banner text is.
/// Nothing here depends on the renderer, so the layout is checked at any
/// screen size without one.
class DmHudLayout {
public:
    /// The DOS pixels between the board's columns and round its text.
    static constexpr int column_gap = 10;
    static constexpr int board_pad = 4;

    static constexpr const char* menu_key = "ESC  MENU";

    /// `bottom`: screen pixels the HUD keeps at the bottom
    /// (DosHud::bottom_pixels); nullopt: the panel's.
    DmHudLayout(retroeng::render::BitmapFont& font,
                retroeng::render::BitmapFont& big, int pixel, int grid,
                int width, int height, std::optional<int> bottom = std::nullopt);

    retroeng::render::BitmapFont& font;
    retroeng::render::BitmapFont& big;
    int pixel;
    int dos;
    int big_pixel;
    int width;
    int height;

    /// The bottom of the view: the panel's top edge.
    int view_bottom;

    /// A status line's pitch in screen pixels (StatusQueue::line_y: the font's
    /// height + 2).
    int line_pitch() const { return (font.line_height() + 2) * pixel; }

    /// The board's row pitch: a status line's, so sixteen players and the two
    /// title rows fit the view above the panel.
    int board_pitch() const { return line_pitch(); }

    /// The score lines' texts: FRAGS n[/limit], RANK r/N and, in a timed round,
    /// the clock.
    static std::vector<std::string> score_texts(int frags, int limit, int rank,
                                                int players,
                                                std::optional<double> time_left);

    /// Score line `index`'s top-right corner: on status line `index`'s row, as
    /// far from the right edge as the status lines are from the left.
    Vec2 score_line(int index) const;

    /// The rectangle a score line covers (its shadow included).
    RectF score_rect(int index, const std::string& text) const;

    /// A status line's rectangle (DosHud::draw_status's place for it).
    RectF status_rect(int index, const std::string& text) const;

    /// The centre line's top-centre: DOS row 40, a fifth of the screen down.
    Vec2 centre_line() const;

    /// Chat line `index` of `count`: at DOS x 4, the newest lowest, above the
    /// line being typed, above the panel.
    Vec2 chat_line(int index, int count) const;

    /// The line being typed: its text's top-left corner.
    Vec2 chat_typed() const;

    /// The box behind the line being typed.
    RectF chat_box(const std::string& text) const;

    /// The board: the box and its column lefts (PLAYER, FRAGS, DEATHS, POINTS,
    /// BOT) and first text row, centred in the view above the panel, each
    /// column as wide as its widest cell: the `heads` lines (the game's name;
    /// the arena and the CLASSES), the column titles, then `rows` players.
    BoardLayout board(const std::vector<std::string>& heads,
                      const std::vector<std::string>& names, int rows) const;

    /// The round's end round the board: the reason (banner font) above it,
    /// ENTER (or the wait) and ESC under it.
    RoundEndLayout round_end(const RectF& board, const std::string& reason,
                             bool host) const;
};

/// What DmHud draws of a DmGame for one frame (DmHud::capture), pooled: drawn
/// on another thread while the next tick runs (the engine-threads plan B1).
struct DmHudFrame {
    float hit_flash = 0.0f;
    bool machine_vision = false;
    bool detector_active = false;
    double clock = 0.0;
    std::vector<net::DetectorMark> marks;

    /// The scanner's plot and where its gun is drawn, while it is in hand.
    std::optional<weapons::ScannerPlot> scanner;
    std::optional<RectF> scanner_at;

    std::vector<DmRow> rows;
    net::DmSettings settings;
    int local_id = 0;
    bool is_host = false;
    double time_left = 0.0;
    std::optional<std::string> centre;
    std::vector<DmChatLine> chat;
    bool chat_open = false;
    std::string chat_text;
    std::optional<std::string> round_over;
};


class DmHud {
public:
    static inline constexpr Vec4 text{0.85f, 1.0f, 0.9f, 1.0f};
    static inline constexpr Vec4 shadow{0.0f, 0.0f, 0.0f, 0.85f};
    static inline constexpr Vec4 mine{0.56f, 1.0f, 0.63f, 1.0f};
    static inline constexpr Vec4 title{0.42f, 0.92f, 0.48f, 1.0f};
    static inline constexpr Vec4 board_fill{0.02f, 0.05f, 0.05f, 0.85f};
    static inline constexpr Vec4 board_edge{0.35f, 0.6f, 0.55f, 1.0f};
    static inline constexpr Vec4 dim{0.02f, 0.03f, 0.05f, 0.7f};
    static inline constexpr Vec4 flash{0.8f, 0.1f, 0.05f, 1.0f};

    /// The machine vision's palette: a machine avatar plays with the VGA
    /// palette set to SKYNTTRM.COL instead of SKYNET.COL ([0x53700] :=
    /// [0x5330d], loaded by FUN_00134a00). Over SKYNET.COL that palette is
    /// c' ~ 0.70*c + (75, 0, 0) per channel (rms 4.7 / 0.3 / 1.9 over the 256
    /// colours; black and the pure reds stay), drawn the way the water's
    /// palette is (WaterLook::fit): (1 - a)*c + a*C over the whole screen, HUD
    /// included.
    static constexpr const char* machine_palette_file = "SKYNTTRM.COL";
    static inline constexpr Vec4 machine_palette{252.4f / 255.0f,
                                                 0.5f / 255.0f,
                                                 1.8f / 255.0f, 0.298f};

    explicit DmHud(retroeng::render::Renderer& renderer);

    /// Queues the read-outs for a `width` x `height` pixel screen, in `hud`'s
    /// text (font, scale, colours). `big`: the banner font of the centre line
    /// and the round's end. `board`: TAB is held. The marks were placed when
    /// the game was caught (capture).
    void draw(const DmHudFrame& game, hud::DosHud& hud,
              retroeng::render::BitmapFont* big, int width, int height,
              bool board);

    /// Copies what draw() reads of `game` into `frame` for a `width` x `height`
    /// screen seen through `view_projection` from `eye` (the marks' places),
    /// for a draw on another thread. `gun`: where the gun in hand is drawn
    /// (WeaponSystem::view_model().placed()), the scanner's plot goes on its
    /// screen. `style`: the HUD's (the view's height under the panel).
    static void capture(net::DmGame& game, DmHudFrame& frame, int width, int height,
                        const retroeng::Mat4& view_projection, const Vec3& eye,
                        std::optional<RectF> gun,
                        hud::HudStyle style = hud::HudStyle::Classic);

private:
    /// "FRAGS n[/limit]", "RANK r/N" and the clock (m:ss, timed rounds) at the
    /// top right, in the status lines' colours and rows.
    void score_lines(const DmHudFrame& game);

    /// The board (dm_game.gd _refresh_scores): the game's name, arena and
    /// CLASSES, then PLAYER / FRAGS / DEATHS / POINTS (NETLEVEL.PRS scoring,
    /// DOS's ranking for the goal) with BOT on the bots, this machine's row in
    /// green. Returns its rectangle in screen pixels.
    RectF scoreboard(const DmHudFrame& game);

    /// Frame lines per board DOS pixel (screen pixels per DOS pixel = height
    /// / this, whole): 2 at 720 lines, 4 at 1080, 5 at 1440. The status
    /// lines' scale is too small for 16 players.
    static constexpr float board_lines_per_dos = 300.0f;

    /// The widest share of the frame the board may take.
    static constexpr float board_max_width = 0.6f;

    /// The board's layout at its own text scale: one DOS pixel
    /// board_lines_per_dos of the height, a whole number of font pixels
    /// (crisp), never below the status lines' and stepped down until the
    /// board fits board_max_width and the view above the panel.
    std::pair<DmHudLayout, BoardLayout> board_scaled(
        const std::vector<std::string>& heads,
        const std::vector<std::string>& names, int rows) const;

    /// FUN_00132b00's marks (MotionDetector::marks): a dot with a black edge
    /// on every player in reach, the name and the range beside it in palette
    /// 0xb8's green, lit while under the crosshair (FUN_00011da0); a dead body
    /// reads "NAME TERMINATED". The offsets are DOS's 320 x 200 pixels scaled
    /// to the screen (doubled on the hi-res grid as DOS doubles them).
    void marks(const DmHudFrame& game);

    /// FUN_0011ff00's plot over the scanner's art at `gun` (screen pixels): a
    /// palette 0xb3 pixel for each blip, the target's in 0x0c and its name
    /// centred on the bar under the screen, one pixel of the low frame being
    /// weapons::ViewModelLayout::scale.
    void scanner_plot(const weapons::ScannerPlot& plot, const RectF& gun,
                      hud::DosHud& hud);
    RectF scale(const RectF& r) const;
    void fill(float x, float y, float w, float h, const Vec4& colour);
    void fill(const RectF& r, const Vec4& colour);
    void say(retroeng::render::BitmapFont& font, const std::string& line,
             const Vec2& at, int pixel, const Vec4& colour,
             retroeng::render::TextAlign align =
                 retroeng::render::TextAlign::left);

    retroeng::render::Renderer& renderer_;
    float unit_ = 1.0f;
    std::optional<DmHudLayout> layout_;
    Vec4 status_;
    Vec4 status_shadow_;
    hud::HudStyle style_ = hud::HudStyle::Classic;
};

}  // namespace skynet::hud
