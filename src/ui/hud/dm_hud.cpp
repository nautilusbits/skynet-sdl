// Port of SkyNet.Game/Net/DmHud.cs.

#include "ui/hud/dm_hud.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

#include "retroeng/render/bitmap_font.h"
#include "retroeng/render/renderer.h"
#include "gameplay/hud/status_queue.h"
#include "net/dm_game.h"
#include "ui/hud/scanner_view.h"
#include "render/weapons/view_model.h"

namespace skynet::hud {

using retroeng::render::BitmapFont;
using retroeng::render::TextAlign;

DmHudLayout::DmHudLayout(BitmapFont& font_, BitmapFont& big_, int pixel_,
                         int grid, int width_, int height_,
                         std::optional<int> bottom)
    : font(font_),
      big(big_),
      pixel(std::max(1, pixel_)),
      dos(pixel * std::max(1, grid)),
      big_pixel(hud::DosHud::pixel_scale(width_, height_)),
      width(width_),
      height(height_),
      view_bottom(height_ - bottom.value_or(
                                 hud::DosHud::panel_pixels(width_, height_))) {}

std::vector<std::string> DmHudLayout::score_texts(
    int frags, int limit, int rank, int players,
    std::optional<double> time_left) {
    std::vector<std::string> lines;
    lines.push_back("FRAGS " + std::to_string(frags) +
                    (limit > 0 ? "/" + std::to_string(limit) : ""));
    lines.push_back("RANK " + std::to_string(rank) + "/" +
                    std::to_string(players));
    if (time_left) {
        const int seconds = std::max(0, static_cast<int>(std::ceil(*time_left)));
        char clock[32];
        std::snprintf(clock, sizeof(clock), "%d:%02d", seconds / 60,
                      seconds % 60);
        lines.push_back(clock);
    }
    return lines;
}

Vec2 DmHudLayout::score_line(int index) const {
    return Vec2{static_cast<float>(width - hud::StatusQueue::line_x * pixel),
                static_cast<float>(hud::StatusQueue::line_y(
                                       index, font.line_height()) *
                                   pixel)};
}

RectF DmHudLayout::score_rect(int index, const std::string& text) const {
    const Vec2 at = score_line(index);
    const float w = static_cast<float>((font.measure(text) + 1) * pixel);
    return RectF{at.x - w + static_cast<float>(pixel), at.y, w,
                 static_cast<float>((font.line_height() + 1) * pixel)};
}

RectF DmHudLayout::status_rect(int index, const std::string& text) const {
    return RectF{
        static_cast<float>(hud::StatusQueue::line_x * pixel),
        static_cast<float>(
            hud::StatusQueue::line_y(index, font.line_height()) * pixel),
        static_cast<float>((font.measure(text) + 1) * pixel),
        static_cast<float>((font.line_height() + 1) * pixel)};
}

Vec2 DmHudLayout::centre_line() const {
    return Vec2{std::floor(static_cast<float>(width) / 2.0f),
                static_cast<float>(40 * big_pixel)};
}

Vec2 DmHudLayout::chat_line(int index, int count) const {
    return Vec2{static_cast<float>(hud::StatusQueue::line_x * dos),
                chat_typed().y -
                    static_cast<float>((count - index) * line_pitch()) -
                    static_cast<float>(2 * dos)};
}

Vec2 DmHudLayout::chat_typed() const {
    return Vec2{static_cast<float>(hud::StatusQueue::line_x * dos + 2 * dos),
                static_cast<float>(view_bottom - 4 * dos -
                                   font.line_height() * pixel)};
}

RectF DmHudLayout::chat_box(const std::string& text) const {
    const Vec2 at = chat_typed();
    const float w = std::max(
        static_cast<float>(160 * dos),
        static_cast<float>((font.measure(text) + 1) * pixel + 4 * dos));
    return RectF{at.x - static_cast<float>(2 * dos),
                 at.y - static_cast<float>(2 * dos),
                 std::min(w, static_cast<float>(width) - at.x),
                 static_cast<float>(font.line_height() * pixel + 4 * dos)};
}

BoardLayout DmHudLayout::board(const std::vector<std::string>& heads,
                               const std::vector<std::string>& names,
                               int rows) const {
    int name = font.measure("PLAYER");
    for (const std::string& n : names) {
        name = std::max(name, font.measure(n));
    }

    const std::array<int, 5> widths{
        name, font.measure("FRAGS"), font.measure("DEATHS"),
        font.measure("POINTS"), font.measure("BOT")};
    std::array<float, 5> columns{};
    float inner = 0.0f;
    for (std::size_t i = 0; i < widths.size(); ++i) {
        columns[i] = inner;
        inner += static_cast<float>(widths[i] * pixel);
        if (i + 1 < widths.size()) {
            inner += static_cast<float>(column_gap * dos);
        }
    }

    for (const std::string& head : heads) {
        inner = std::max(inner,
                         static_cast<float>(font.measure(head) * pixel));
    }

    const float w = inner + static_cast<float>(2 * board_pad * dos);
    const float h = static_cast<float>(board_pitch()) *
                        static_cast<float>(rows + heads.size() + 1) -
                    static_cast<float>(2 * pixel) +
                    static_cast<float>(2 * board_pad * dos);
    const float x = std::nearbyint((static_cast<float>(width) - w) / 2.0f);
    const float y = std::nearbyint(
        std::max(0.0f, (static_cast<float>(view_bottom) - h) / 2.0f));
    for (float& column : columns) {
        column += x + static_cast<float>(board_pad * dos);
    }

    return BoardLayout{RectF{x, y, w, h}, columns,
                       y + static_cast<float>(board_pad * dos)};
}

RoundEndLayout DmHudLayout::round_end(const RectF& board_,
                                       const std::string& reason,
                                       bool host) const {
    (void)reason;
    const float mid = std::floor(static_cast<float>(width) / 2.0f);
    const float reason_y = std::max(
        0.0f, board_.top() -
                  static_cast<float>((big.line_height() + 4) * big_pixel));
    const float key_y = board_.bottom() + static_cast<float>(4 * dos);
    return RoundEndLayout{Vec2{mid, reason_y},
                          host ? "ENTER  NEW ROUND"
                               : "WAITING FOR THE HOST",
                          Vec2{mid, key_y},
                          Vec2{mid, key_y + static_cast<float>(line_pitch())}};
}

DmHud::DmHud(retroeng::render::Renderer& renderer) : renderer_(renderer) {}

void DmHud::draw(const DmHudFrame& game, hud::DosHud& hud, BitmapFont* big,
                 int width, int height, bool board_held) {
    BitmapFont* font = hud.text_font();
    if (font == nullptr || width <= 0 || height <= 0) {
        return;
    }

    unit_ = retroeng::render::Renderer::canvas_height /
            static_cast<float>(height);
    style_ = hud.style();
    layout_.emplace(*font, big != nullptr ? *big : *font,
                    hud.text_scale(width, height), hud.text_grid(), width,
                    height, hud.bottom_pixels(width, height));
    const DmHudLayout& l = *layout_;
    status_ = hud.colour(hud::DosHud::status_index);
    status_shadow_ = hud.colour(hud::DosHud::status_shadow_index);

    if (game.hit_flash > 0.0f) {
        Vec4 colour = flash;
        colour.w = game.hit_flash;
        fill(0.0f, 0.0f, static_cast<float>(width), static_cast<float>(height),
             colour);
    }

    if (game.machine_vision) {
        marks(game);
        fill(0.0f, 0.0f, static_cast<float>(width), static_cast<float>(height),
             machine_palette);
    } else if (game.scanner && game.scanner_at) {
        scanner_plot(*game.scanner, *game.scanner_at, hud);
    }

    score_lines(game);

    // Not under the board: the board and the round's end have the screen's
    // middle.
    if (game.centre && !board_held && !game.round_over) {
        say(l.big, *game.centre, l.centre_line(), l.big_pixel, text,
            TextAlign::centre);
    }

    // The chat log ends above the line being typed, the newest lowest.
    for (std::size_t i = 0; i < game.chat.size(); ++i) {
        say(l.font, game.chat[i].text,
            l.chat_line(static_cast<int>(i),
                        static_cast<int>(game.chat.size())),
            l.pixel, game.chat[i].colour);
    }

    if (game.chat_open) {
        const std::string typed = "SAY: " + game.chat_text + "_";
        fill(l.chat_box(typed), board_fill);
        say(l.font, typed, l.chat_typed(), l.pixel, text);
    }

    if (game.round_over) {
        fill(0.0f, 0.0f, static_cast<float>(width), static_cast<float>(height),
             dim);
        const RectF box = scoreboard(game);
        const RoundEndLayout end =
            l.round_end(box, *game.round_over, game.is_host);
        say(l.big, *game.round_over, end.reason, l.big_pixel, title,
            TextAlign::centre);
        say(l.font, end.key, end.key_at, l.pixel, text, TextAlign::centre);
        say(l.font, DmHudLayout::menu_key, end.menu_at, l.pixel, text,
            TextAlign::centre);
    } else if (board_held) {
        scoreboard(game);
    }
}

void DmHud::capture(net::DmGame& game, DmHudFrame& frame, int width, int height,
                    const retroeng::Mat4& view_projection, const Vec3& eye,
                    std::optional<RectF> gun, hud::HudStyle style) {
    frame.hit_flash = game.hit_flash();
    frame.machine_vision = game.machine_vision();
    frame.detector_active = game.detector_active();
    frame.clock = game.clock();

    frame.marks.clear();
    if (frame.machine_vision) {
        std::vector<const net::DmAvatar*> bodies;
        bodies.reserve(game.avatars().size());
        for (const auto& entry : game.avatars()) {
            bodies.push_back(&entry.second);
        }
        const float view_height = static_cast<float>(
            height - hud::DosHud::panel_pixels(width, height, style));
        frame.marks = net::MotionDetector::marks(
            bodies, eye, view_projection, static_cast<float>(width),
            view_height, static_cast<float>(height));
    }

    if (frame.detector_active) {
        frame.scanner = game.scanner();
        frame.scanner_at = gun;
    } else {
        frame.scanner.reset();
        frame.scanner_at.reset();
    }

    frame.rows.clear();
    for (const net::DmPlayer* p : game.scoreboard()) {
        frame.rows.push_back(DmRow{p->id, p->name, p->frags, p->deaths,
                                   p->points, p->bot});
    }

    frame.settings = game.settings();
    frame.local_id = game.local_id();
    frame.is_host = game.is_host();
    frame.time_left = game.time_left();
    frame.centre = game.centre();
    frame.chat.clear();
    for (const net::DmChat::Line& line : game.chat().lines()) {
        frame.chat.push_back(DmChatLine{line.text, line.colour});
    }
    frame.chat_open = game.chat().is_open();
    frame.chat_text = game.chat().text();
    frame.round_over = game.round_over();
}

void DmHud::score_lines(const DmHudFrame& game) {
    const std::vector<DmRow>& rows = game.rows;
    int rank = 0;
    for (std::size_t i = 0; i < rows.size(); ++i) {
        if (rows[i].id == game.local_id) {
            rank = static_cast<int>(i) + 1;
            break;
        }
    }

    const std::vector<std::string> lines = DmHudLayout::score_texts(
        rank > 0 ? rows[static_cast<std::size_t>(rank - 1)].frags : 0,
        game.settings.frag_limit(), rank, static_cast<int>(rows.size()),
        game.settings.time_limit_minutes > 0
            ? std::optional<double>(game.time_left)
            : std::nullopt);
    for (std::size_t i = 0; i < lines.size(); ++i) {
        retroeng::render::text_batcher::draw_shadowed(
            renderer_, layout_->font, lines[i],
            layout_->score_line(static_cast<int>(i)) * unit_,
            static_cast<float>(layout_->pixel) * unit_, status_,
            status_shadow_, 1, TextAlign::right);
    }
}

RectF DmHud::scoreboard(const DmHudFrame& game) {
    const net::DmSettings& s = game.settings;
    char map_line[256];
    const std::string arena = net::DmProtocol::rules_name(s.classes);
    std::snprintf(map_line, sizeof(map_line), "MAP.%03d %s   %s CLASSES",
                  s.map, s.arena.c_str(), arena.c_str());
    const std::vector<std::string> heads{s.server_name, map_line};

    std::vector<std::string> names;
    names.reserve(game.rows.size());
    for (const DmRow& row : game.rows) {
        names.push_back(row.name);
    }

    const auto [l, board] =
        board_scaled(heads, names, static_cast<int>(game.rows.size()));
    fill(board.box, board_fill);
    renderer_.frame_rect(scale(board.box),
                         static_cast<float>(l.dos) * unit_, board_edge);

    float ty = board.top;
    for (const std::string& head : heads) {
        say(l.font, head, Vec2{board.columns[0], ty}, l.pixel, title);
        ty += static_cast<float>(l.board_pitch());
    }

    const std::array<const char*, 4> titles{"PLAYER", "FRAGS", "DEATHS",
                                            "POINTS"};
    for (std::size_t i = 0; i < titles.size(); ++i) {
        say(l.font, titles[i], Vec2{board.columns[i], ty}, l.pixel, title);
    }

    for (const DmRow& p : game.rows) {
        ty += static_cast<float>(l.board_pitch());
        const Vec4 colour = p.id == game.local_id ? mine : text;
        const std::array<std::string, 5> cells{
            p.name, std::to_string(p.frags), std::to_string(p.deaths),
            std::to_string(p.points), p.bot ? "BOT" : ""};
        for (std::size_t i = 0; i < cells.size(); ++i) {
            say(l.font, cells[i], Vec2{board.columns[i], ty}, l.pixel, colour);
        }
    }

    return board.box;
}

std::pair<DmHudLayout, BoardLayout> DmHud::board_scaled(
    const std::vector<std::string>& heads,
    const std::vector<std::string>& names, int rows) const {
    const DmHudLayout& l = *layout_;
    const int grid = l.dos / l.pixel;
    const int dos = std::max(
        1, static_cast<int>(std::round(static_cast<float>(l.height) /
                                       board_lines_per_dos)));
    const int bottom = l.height - l.view_bottom;
    const float widest = static_cast<float>(l.width) * board_max_width;
    for (int pixel = dos / grid; pixel > l.pixel; --pixel) {
        const DmHudLayout big(l.font, l.big, pixel, grid, l.width, l.height,
                              bottom);
        const BoardLayout board = big.board(heads, names, rows);
        if (board.box.width <= widest &&
            board.box.bottom() <= static_cast<float>(l.view_bottom)) {
            return {big, board};
        }
    }

    return {l, l.board(heads, names, rows)};
}

void DmHud::marks(const DmHudFrame& game) {
    const DmHudLayout& l = *layout_;
    const float k = static_cast<float>(l.dos);
    const Vec2 crosshair =
        hud::DosHud::view_centre(l.width, l.height, style_);
    const float half = std::max(
        net::MotionDetector::dot_dos_pixels * static_cast<float>(l.height) / 200.0f *
            0.5f,
        3.0f);
    for (const net::DetectorMark& m : game.marks) {
        const float x = m.at.x;
        const float y = m.at.y;
        if (m.dead) {
            say(l.font, m.name + " TERMINATED", Vec2{x - 48.0f * k, y},
                l.pixel, net::MotionDetector::colour);
            continue;
        }

        const Vec4 colour =
            net::MotionDetector::flashes(m.at, crosshair,
                                    static_cast<float>(l.width),
                                    static_cast<float>(l.height), game.clock)
                ? net::MotionDetector::lit
                : net::MotionDetector::colour;
        fill(RectF{x - half - 1.0f, y - half - 1.0f, half * 2.0f + 2.0f,
                   half * 2.0f + 2.0f},
             shadow);
        fill(RectF{x - half, y - half, half * 2.0f, half * 2.0f}, colour);
        // DOS places text by its top-left corner.
        say(l.font, m.name, Vec2{x + 4.0f * k, y - 6.0f * k}, l.pixel, colour);
        say(l.font, net::MotionDetector::range(m.distance),
            Vec2{x + 4.0f * k, y + 2.0f * k}, l.pixel, colour);
    }
}

void DmHud::scanner_plot(const weapons::ScannerPlot& plot, const RectF& gun,
                         hud::DosHud& hud) {
    ScannerView::draw(renderer_, plot, gun, hud, layout_->width,
                      layout_->height);
}

RectF DmHud::scale(const RectF& r) const {
    return RectF{r.x * unit_, r.y * unit_, r.width * unit_, r.height * unit_};
}

void DmHud::fill(float x, float y, float w, float h, const Vec4& colour) {
    fill(RectF{x, y, w, h}, colour);
}

void DmHud::fill(const RectF& r, const Vec4& colour) {
    renderer_.fill_rect(scale(r), colour);
}

void DmHud::say(BitmapFont& font, const std::string& line, const Vec2& at,
                int pixel, const Vec4& colour, TextAlign align) {
    const Vec2 rounded{std::nearbyint(at.x), std::nearbyint(at.y)};
    retroeng::render::text_batcher::draw_shadowed(
        renderer_, font, line, rounded * unit_,
        static_cast<float>(pixel) * unit_, colour, shadow, 1, align);
}

}  // namespace skynet::hud
