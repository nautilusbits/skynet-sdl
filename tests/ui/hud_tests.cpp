#include "support/test_support.h"

#include <cmath>
#include <string>
#include <vector>

#include "retroeng/core/math.h"
#include "formats/fnt_font.h"
#include "ui/hud/dos_hud.h"
#include "ui/hud/end_banner.h"
#include "gameplay/hud/hud_font.h"
#include "gameplay/hud/hud_state.h"
#include "data/location_names.h"
#include "gameplay/hud/message_box.h"
#include "ui/hud/modern_layout.h"
#include "ui/hud/reticle_shape.h"
#include "gameplay/hud/status_queue.h"
#include "gameplay/hud/text_layout.h"
#include "gameplay/hud/ui_metrics.h"

namespace skynet_tests {
namespace {

using namespace skynet::hud;
using skynet::HudArtSet;
using skynet::data::LocationNames;
using skynet::formats::ByteSpan;
using skynet::formats::FntFont;

bool near(float expected, float actual) {
    return std::fabs(expected - actual) < 1e-4f;
}

void put_u16(std::vector<std::uint8_t>& bytes, std::uint16_t value) {
    bytes.push_back(static_cast<std::uint8_t>(value));
    bytes.push_back(static_cast<std::uint8_t>(value >> 8));
}

/// CP866 'П': a letter of a localized FNT, past ASCII.
constexpr int cp866_pe = 0x8F;

/// A font with an 'A' (3 wide), a '!', a CP866 'П' (2 wide) and an empty 'a'
/// slot, as the FNT tests build it.
std::vector<std::uint8_t> font(int line_height = 3) {
    std::vector<std::uint8_t> bytes;
    put_u16(bytes, 4);
    put_u16(bytes, static_cast<std::uint16_t>(line_height));

    int data = FntFont::header_size;
    for (int i = 0; i < FntFont::glyph_count; ++i) {
        const int codepoint = FntFont::first_codepoint + i;
        put_u16(bytes, static_cast<std::uint16_t>(data + i * 32));
        put_u16(bytes, static_cast<std::uint16_t>(
                           codepoint == 'A'        ? 3
                           : codepoint == cp866_pe ? 2
                           : codepoint == '!'      ? 1
                                                   : 0));
    }

    for (int i = 0; i < FntFont::glyph_count; ++i) {
        const int codepoint = FntFont::first_codepoint + i;
        int rows[3] = {0, 0, 0};
        int count = 0;
        if (codepoint == 'A') {
            rows[0] = 0b010 << 13;
            rows[1] = 0b101 << 13;
            rows[2] = 0b111 << 13;
            count = 3;
        } else if (codepoint == '!') {
            rows[0] = 0x8000;
            rows[1] = 0;
            rows[2] = 0x8000;
            count = 3;
        } else if (codepoint == cp866_pe) {
            rows[0] = 0b11 << 14;
            rows[1] = 0b11 << 14;
            rows[2] = 0b11 << 14;
            count = 3;
        }
        for (int r = 0; r < 16; ++r) {
            put_u16(bytes, static_cast<std::uint16_t>(r < count ? rows[r] : 0));
        }
    }
    return bytes;
}

/// One pixel per character, the tests' font.
int one(char) { return 1; }

void test_state_and_format() {
    const HudState empty = HudState::empty();
    CHECK_EQ(1000.0f, empty.max_health);
    CHECK_EQ(-1, empty.primary_record);
    CHECK_EQ(-1, empty.primary_ammo);
    CHECK_EQ(-1, empty.secondary_record);
    CHECK_EQ(-1, empty.secondary_ammo);
    CHECK_EQ(-1, empty.bearing);
    CHECK(empty.vehicle == HudVehicle::None);
    CHECK(!empty.aim_point.has_value());

    // Slot -> DOS record tables.
    CHECK_EQ(14, HudRecords::pool_record(5));
    CHECK_EQ(15, HudRecords::pool_record(6));
    CHECK_EQ(16, HudRecords::pool_record(2));
    CHECK_EQ(18, HudRecords::pool_record(8));
    CHECK_EQ(19, HudRecords::pool_record(9));
    CHECK_EQ(-1, HudRecords::pool_record(17));
    CHECK_EQ(-1, HudRecords::pool_record(11));
    CHECK_EQ(25, HudRecords::vehicle_second_record(HudVehicle::Jeep));
    CHECK_EQ(22, HudRecords::vehicle_second_record(HudVehicle::Hk));
    CHECK_EQ(-1, HudRecords::vehicle_second_record(HudVehicle::None));

    // Counts: no pool hidden, clamped but not zero-padded.
    CHECK(!HudFormat::primary_count(-1).has_value());
    CHECK_EQ(std::string("0"), *HudFormat::primary_count(0));
    CHECK_EQ(std::string("9999"), *HudFormat::primary_count(10000));
    CHECK(!HudFormat::secondary_count(-1).has_value());
    CHECK_EQ(std::string("42"), *HudFormat::secondary_count(42));
    CHECK_EQ(std::string("999"), *HudFormat::secondary_count(1000));

    // RADCOUNT: SAFE < 1, CAUTION < 35, DANGER beyond.
    CHECK_EQ(0, HudFormat::rad_frame(0.0f));
    CHECK_EQ(0, HudFormat::rad_frame(0.9f));
    CHECK_EQ(1, HudFormat::rad_frame(1.0f));
    CHECK_EQ(1, HudFormat::rad_frame(34.9f));
    CHECK_EQ(2, HudFormat::rad_frame(35.0f));

    // PANELBAR: round(41 x v), at least 1 while v > 0.
    CHECK_EQ(0, HudFormat::bar_fill(0.0f));
    CHECK_EQ(1, HudFormat::bar_fill(0.001f));
    CHECK_EQ(21, HudFormat::bar_fill(0.5f));
    CHECK_EQ(41, HudFormat::bar_fill(1.0f));
    CHECK_EQ(41, HudFormat::bar_fill(2.0f));
    CHECK_EQ(0, HudFormat::bar_fill(-1.0f));
    CHECK_EQ(0, HudFormat::bar_fill(std::nanf("")));

    // COMPASS.IMG's scroll, never positive.
    CHECK_EQ(0, HudFormat::compass_scroll(0));
    CHECK_EQ(0, HudFormat::compass_scroll(1));
    CHECK_EQ(-1, HudFormat::compass_scroll(14));
    CHECK_EQ(-148, HudFormat::compass_scroll(2047));

    // Bearings: clockwise radians wrapped into 11-bit units, plus north.
    constexpr float pi = 3.14159265358979323846f;
    CHECK_EQ(0, HudFormat::bearing(0.0f));
    CHECK_EQ(512, HudFormat::bearing(pi * 0.5f));
    CHECK_EQ(1536, HudFormat::bearing(pi * 1.5f));
    CHECK_EQ(0, HudFormat::bearing(pi * 2.0f));
    CHECK_EQ(1536, HudFormat::bearing(-pi * 0.5f));
    CHECK_EQ(1024, HudFormat::bearing(0.0f, 180));
    CHECK_EQ(2042, HudFormat::bearing(0.0f, 359));
    CHECK_EQ(2042, HudFormat::bearing(0.0f, 720));
    CHECK_EQ(0, HudFormat::bearing(0.0f, -10));
}

void test_text_layout() {
    const Advance advance = one;

    // A break after the last space, then the rest of the word re-measured.
    CHECK_EQ(std::string("hello \r\nworld"),
             wrap("hello world", advance, 10));

    // DOS line breaks become spaces.
    CHECK_EQ(std::string("ab cd"), wrap("ab\r\ncd", advance, 100));
    CHECK_EQ(std::string("ab cd"), wrap("ab\ncd", advance, 100));

    // A word with no space breaks where it is.
    CHECK_EQ(std::string("abcd\r\nefgh\r\nijkl"),
             wrap("abcdefghijkl", advance, 5));

    // Nothing to wrap; a line exactly as wide as the box still breaks before
    // its last character, as DOS measures.
    CHECK_EQ(std::string(""), wrap("", advance, 10));
    CHECK_EQ(std::string("ab\r\nc"), wrap("abc", advance, 3));

    std::vector<std::string> l = lines("aa \r\nbb \r\ncc");
    CHECK_EQ(std::size_t(3), l.size());
    CHECK_EQ(std::string("aa "), l[0]);
    CHECK_EQ(std::string("cc"), l[2]);
    const std::vector<std::string> none = lines("");
    CHECK_EQ(std::size_t(1), none.size());
    CHECK(none[0].empty());
}

void test_status_queue() {
    StatusQueue queue;
    CHECK(queue.push("A LINE"));
    CHECK_EQ(1, queue.count());
    CHECK_EQ(StatusQueue::white_colour, queue.entries()[0].colour);
    CHECK(std::fabs(queue.entries()[0].left - StatusQueue::default_seconds) <
          1e-4f);
    CHECK_EQ(static_cast<float>(StatusQueue::life_ticks) /
                 StatusQueue::clock_hz,
             StatusQueue::default_seconds);

    // Empty lines and lines past 39 characters.
    CHECK(!queue.push(""));
    const std::string long_text(50, 'x');
    CHECK(queue.push(long_text, StatusQueue::network_colour, 1.0f));
    CHECK_EQ(std::size_t(StatusQueue::max_chars),
             queue.entries()[1].text.size());
    CHECK_EQ(StatusQueue::network_colour, queue.entries()[1].colour);

    // A line is gone once its time is used up.
    queue.tick(0.5f);
    CHECK_EQ(2, queue.count());
    queue.tick(0.5f);
    CHECK_EQ(1, queue.count());
    CHECK_EQ(std::string("A LINE"), queue.lines()[0]);

    // At most 21 entries; a push past that is dropped.
    StatusQueue full;
    for (int i = 0; i < StatusQueue::capacity; ++i) {
        CHECK(full.push("LINE " + std::to_string(i)));
    }
    CHECK(!full.push("TOO MANY"));
    full.clear();
    CHECK_EQ(0, full.count());

    CHECK_EQ(3, StatusQueue::line_y(0, 5));
    CHECK_EQ(17, StatusQueue::line_y(2, 5));
    CHECK_EQ(4, StatusQueue::line_x);
}

void test_modern_layout() {
    // A whole unit nearest the frame's lines per 400, at least 1 (half up).
    CHECK_EQ(2, ModernLayout::for_size(1280, 720).unit);
    CHECK_EQ(3, ModernLayout::for_size(1920, 1080).unit);
    CHECK_EQ(1, ModernLayout::for_size(320, 200).unit);

    const ModernLayout l = ModernLayout::for_size(320, 200);
    CHECK_EQ(6.0f, l.thrown().x);
    CHECK_EQ(177.0f, l.thrown().y);
    CHECK_EQ(39.0f, l.thrown().width);
    CHECK_EQ(17.0f, l.thrown().height);
    CHECK_EQ(49.0f, l.primary().x);
    CHECK_EQ(83.0f, l.primary().width);
    CHECK_EQ(166.0f, l.health().y);
    CHECK_EQ(126.0f, l.health().width);
    CHECK_EQ(8.0f, l.health().height);
    CHECK_EQ(158.0f, l.armour().y);
    CHECK_EQ(145.0f, l.rad().y);
    CHECK_EQ(41.0f, l.rad().width);
    CHECK_EQ(10.0f, l.rad().height);
    CHECK_EQ(6.0f, l.plate().x);
    CHECK_EQ(145.0f, l.plate().y);
    CHECK_EQ(126.0f, l.plate().width);
    CHECK_EQ(194.0f, l.plate().bottom());
    CHECK_EQ(70.0f, l.bar(l.health()).x);
    CHECK_EQ(167.0f, l.bar(l.health()).y);
    CHECK_EQ(62.0f, l.bar(l.health()).width);
    CHECK_EQ(5.0f, l.bar(l.health()).height);
    CHECK_EQ(141.0f, l.compass().x);
    CHECK_EQ(6.0f, l.compass().y);
    CHECK_EQ(37.0f, l.compass().width);
    CHECK_EQ(14.0f, l.compass().height);
    CHECK_EQ(112.0f, l.message_ceiling());
    CHECK_EQ(1, l.text_pixel(1));
    CHECK_EQ(1, l.text_pixel(2));
    CHECK_EQ(2, ModernLayout::for_size(1280, 720).text_pixel(1));
    CHECK_EQ(1, ModernLayout::for_size(1280, 720).text_pixel(2));

    // The message box sits at the bottom right, padded.
    const retroeng::render::RectF no_avoid{};
    const auto box = l.messages(retroeng::Vec2{100.0f, 20.0f}, no_avoid);
    CHECK_EQ(208.0f, box.x);
    CHECK_EQ(168.0f, box.y);
    CHECK_EQ(106.0f, box.width);
    CHECK_EQ(26.0f, box.height);

    // Over the touch buttons: above them, clear of the crosshair.
    const retroeng::render::RectF buttons{200.0f, 150.0f, 100.0f, 44.0f};
    const auto above = l.messages(retroeng::Vec2{100.0f, 20.0f}, buttons);
    CHECK_EQ(208.0f, above.x);
    CHECK_EQ(118.0f, above.y);

    // Past the ceiling beside them, but that would cross the plate: above.
    const retroeng::render::RectF low_buttons{200.0f, 100.0f, 100.0f, 80.0f};
    const auto forced = l.messages(retroeng::Vec2{100.0f, 20.0f}, low_buttons);
    CHECK_EQ(208.0f, forced.x);
    CHECK_EQ(68.0f, forced.y);

    // Lines under the ceiling at 12 px each, at least 1.
    CHECK_EQ(6, l.message_rows(106.0f, 12.0f, 1.0f, no_avoid));
    CHECK_EQ(1, l.message_rows(106.0f, 400.0f, 1.0f, no_avoid));
}

void test_reticle_shape() {
    // No pixels, no shape.
    const std::vector<std::uint8_t> blank(16, 0);
    const ReticleShape none =
        ReticleShape::from(4, 4, blank.data(), blank.size());
    CHECK(none.arcs().empty());
    CHECK(none.rects().empty());

    // A short image is rejected.
    const std::vector<std::uint8_t> tiny{1};
    const ReticleShape short_image =
        ReticleShape::from(4, 4, tiny.data(), tiny.size());
    CHECK(short_image.arcs().empty());
    CHECK(short_image.rects().empty());

    // One pixel is one rect, half a pixel up-left of the centre.
    const std::vector<std::uint8_t> dot{1};
    const ReticleShape single =
        ReticleShape::from(1, 1, dot.data(), dot.size());
    CHECK(single.arcs().empty());
    CHECK_EQ(std::size_t(1), single.rects().size());
    CHECK_EQ(-0.5f, single.rects()[0].x);
    CHECK_EQ(-0.5f, single.rects()[0].y);
    CHECK_EQ(1.0f, single.rects()[0].width);
    CHECK_EQ(1.0f, single.rects()[0].height);

    // A bar off the centre is a row run, in pixels from the centre.
    std::vector<std::uint8_t> bar(4 * 4, 0);
    bar[0] = bar[1] = bar[2] = 1;
    const ReticleShape bar_shape =
        ReticleShape::from(4, 4, bar.data(), bar.size());
    CHECK(bar_shape.arcs().empty());
    CHECK_EQ(std::size_t(1), bar_shape.rects().size());
    CHECK_EQ(-2.0f, bar_shape.rects()[0].x);
    CHECK_EQ(-2.0f, bar_shape.rects()[0].y);
    CHECK_EQ(3.0f, bar_shape.rects()[0].width);
    CHECK_EQ(1.0f, bar_shape.rects()[0].height);

    // A ring of radius 8 becomes one arc round the centre, no rects.
    const int w = 40;
    const int h = 40;
    std::vector<std::uint8_t> ring(static_cast<std::size_t>(w) * h, 0);
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            const float dx = static_cast<float>(x) + 0.5f - w * 0.5f;
            const float dy = static_cast<float>(y) + 0.5f - h * 0.5f;
            const int k = static_cast<int>(
                std::nearbyint(std::sqrt(dx * dx + dy * dy)));
            if (k == 8) {
                ring[static_cast<std::size_t>(y) * w +
                     static_cast<std::size_t>(x)] = 1;
            }
        }
    }
    const ReticleShape circle =
        ReticleShape::from(w, h, ring.data(), ring.size());
    CHECK_EQ(std::size_t(1), circle.arcs().size());
    CHECK(circle.arcs()[0].radius > 7.5f);
    CHECK(circle.arcs()[0].radius < 8.5f);
    constexpr float tau = 6.28318530717958647692f;
    const float span = circle.arcs()[0].to - circle.arcs()[0].from;
    CHECK(span > tau - 0.5f);
    CHECK(circle.rects().empty());
}

void test_location_names() {
    LocationNames names("YOU ENTERED",
                        {{11, "THE TIKI GRAND HOTEL"},
                         {11, "THE SECOND ROW"},
                         {340, "BUILDING"}});
    CHECK_EQ(std::string("YOU ENTERED"), names.prefix());
    CHECK_EQ(std::string("THE TIKI GRAND HOTEL"), *names.name_of(11));
    CHECK(!names.name_of(2).has_value());
    CHECK_EQ(std::string("YOU ENTERED BUILDING"), *names.entered_line(340));
    CHECK(!names.entered_line(2).has_value());
    CHECK_EQ(std::size_t(3), names.rows().size());

    // No prefix, no line.
    const LocationNames no_prefix("", {{11, "THE TIKI GRAND HOTEL"}});
    CHECK(!no_prefix.entered_line(11).has_value());
    CHECK(!LocationNames::empty().entered_line(11).has_value());

    CHECK_EQ(0x26, LocationNames::row_size);
    CHECK_EQ(36, LocationNames::name_size);
    CHECK_EQ(512, LocationNames::max_rows);
}

void test_message_box() {
    MessageBox box(one);
    int sound = 0;
    box.sound_requested = [&sound](int id) { sound = id; };

    box.start("HELLO");
    CHECK_EQ(MessageBox::sound_id, sound);
    CHECK_EQ(std::string("HELLO"), box.stream());
    CHECK(box.typing());
    CHECK_EQ(std::size_t(1), box.text().size());
    CHECK(box.text()[0].empty());
    CHECK_EQ(MessageBox::wrap_px, box.wrap_width());
    CHECK_EQ(MessageBox::lines_count, box.line_count());

    // 30 characters a second: 0.05 s is one and a half, so one is typed.
    CHECK(box.tick(0.05f));
    CHECK_EQ(std::string("H"), box.text()[0]);
    CHECK(box.typing());
    box.finish();
    CHECK(!box.typing());
    CHECK_EQ(std::string("HELLO"), box.text()[0]);

    // Objectives of 2 characters or fewer are ignored.
    sound = 0;
    box.show_objective("AB");
    CHECK_EQ(0, sound);
    CHECK_EQ(std::string("HELLO"), box.text()[0]);
    box.show_objective("ABC", false);
    CHECK_EQ(0, sound);
    CHECK_EQ(std::string("ABC"), box.stream());
    box.finish();
    CHECK_EQ(std::string("ABC"), box.text()[0]);

    // A small box: the oldest line scrolls off, typed keeps every line.
    box.set_layout(one, 3, 2);
    box.start("aa bb cc", false);
    CHECK_EQ(std::string("aa \r\nbb \r\ncc"), box.stream());
    box.finish();
    CHECK_EQ(std::size_t(2), box.text().size());
    CHECK_EQ(std::string("bb "), box.text()[0]);
    CHECK_EQ(std::string("cc"), box.text()[1]);
    CHECK_EQ(std::size_t(3), box.typed().size());
    CHECK_EQ(std::string("aa "), box.typed()[0]);

    // A new layout rewraps and retypes to where the old one was.
    MessageBox relayout(one);
    relayout.start("aa bb cc", false);
    relayout.tick(0.1f);  // 3 characters
    CHECK_EQ(std::string("aa "), relayout.text()[0]);
    relayout.set_layout(one, 3, 2);
    CHECK_EQ(std::string("aa \r\nbb \r\ncc"), relayout.stream());
    CHECK_EQ(std::string("aa "), relayout.text()[0]);
    CHECK(relayout.typing());
    CHECK_EQ(std::size_t(1), relayout.text().size());

    // Clear empties it.
    relayout.clear();
    CHECK(relayout.text().empty());
    CHECK(relayout.typed().empty());
    CHECK(relayout.stream().empty());
    CHECK(!relayout.typing());
    CHECK(!relayout.tick(1.0f));

    CHECK_EQ(0x62, MessageBox::wrap_px);
    CHECK_EQ(0xC4, MessageBox::hi_res_wrap_px);
    CHECK_EQ(5, MessageBox::lines_count);
    CHECK_EQ(6, MessageBox::hi_res_lines);
    CHECK_EQ(0x51, MessageBox::sound_id);
}

void test_hud_font() {
    CHECK_EQ(std::string("FONT0004.FNT"), font_file_name(4));
    CHECK_EQ(std::string("FONT0011.FNT"), font_file_name(11));
    CHECK_EQ(8, hi_res_font(0));
    CHECK_EQ(9, hi_res_font(1));
    CHECK_EQ(10, hi_res_font(4));
    CHECK_EQ(11, hi_res_font(7));
    CHECK_EQ(3, hi_res_font(3));

    const std::vector<std::uint8_t> bytes = font();
    const auto parsed = FntFont::parse(ByteSpan{bytes});
    CHECK(parsed.has_value());
    const retroeng::render::BitmapFont built = from_fnt(*parsed);
    CHECK_EQ(3, built.line_height());
    // Glyphs advance their width + 1; the lower case borrows the capital;
    // a space advances the em width.
    CHECK_EQ(4, built.advance('A'));
    CHECK_EQ(4, built.advance('a'));
    CHECK_EQ(2, built.advance('!'));
    CHECK_EQ(4, built.advance(' '));

    // DOS text is one byte a glyph; the engine decodes UTF-8. A localized
    // font's letters (CP866 'П' = 0x8F) reach it as U+0080..U+00FF.
    CHECK_EQ(std::string("AB !"), dos_utf8("AB !"));
    CHECK_EQ(std::string("\xC2\x8F\xC3\xBF"), dos_utf8("\x8F\xFF"));
    CHECK_EQ(3, built.advance(cp866_pe));
    CHECK_EQ(3 + 2, built.measure(dos_utf8("\x8F!")));

    // The radio box wraps by DOS bytes: a letter past 0x7F advances its own
    // glyph, not a space (#106), so "П!П" wraps inside 3 + 2 + 3 px.
    CHECK_EQ(3, dos_advance(built, '\x8F'));
    const Advance by_byte = [&built](char c) { return dos_advance(built, c); };
    CHECK_EQ(std::string("\x8F!\r\n\x8F"), wrap("\x8F!\x8F", by_byte, 6));

    // The origin decides, never the bytes: a mod name "Мод" read from UTF-8
    // stays; a CP866 "сам" from DOS data converts though it is valid UTF-8.
    const std::string mod_name = "\xD0\x9C\xD0\xBE\xD0\xB4";
    CHECK_EQ(mod_name, font_text(mod_name, TextOrigin::utf8));
    CHECK_EQ(std::string("\xC3\xA1\xC2\xA0\xC2\xAC"),
             font_text("\xE1\xA0\xAC", TextOrigin::dos));
}

void test_end_banner_and_dos_statics() {
    using retroeng::render::Rect;

    // 1:1 on a 320 x 200 screen, centred on the view centre (160, 80).
    const Rect classic = EndBanner::place(100, 50, false, 320, 200);
    CHECK_EQ(110, classic.x);
    CHECK_EQ(55, classic.y);
    CHECK_EQ(100, classic.width);
    CHECK_EQ(50, classic.height);

    // The hi-res art counted in 480-line screens; the panel scales with the
    // window.
    const Rect hires = EndBanner::place(100, 50, true, 640, 480);
    CHECK_EQ(270, hires.x);
    CHECK_EQ(175, hires.y);
    CHECK_EQ(100, hires.width);
    CHECK_EQ(50, hires.height);

    // The MODERN HUD has no panel, so the centre is the frame's.
    const Rect modern = EndBanner::place(100, 50, false, 320, 200,
                                         HudStyle::Modern);
    CHECK_EQ(110, modern.x);
    CHECK_EQ(75, modern.y);

    // 720 lines per 200 is 3.6: a whole 4x blow-up.
    const Rect scaled = EndBanner::place(10, 4, false, 1280, 720);
    CHECK_EQ(620, scaled.x);
    CHECK_EQ(272, scaled.y);
    CHECK_EQ(40, scaled.width);
    CHECK_EQ(16, scaled.height);

    // DOS's 640 x 480 scale and the message box's rows.
    CHECK_EQ(74, DosHud::hi_res_x(37));
    CHECK_EQ(391, DosHud::hi_res_y(163));
    CHECK_EQ(79, DosHud::hi_res_y(33));
    CHECK_EQ(5, DosHud::message_lines(33, 5));
    CHECK_EQ(6, DosHud::message_lines(79, 11));
    CHECK_EQ(196 - 163, DosHud::message_box_rows);

    // Whole-pixel panel scales.
    CHECK_EQ(4, DosHud::pixel_scale(1280, 720));
    CHECK_EQ(2, DosHud::pixel_scale(640, 480));
    CHECK_EQ(1, DosHud::pixel_scale(320, 200));
    CHECK_EQ(1, DosHud::pixel_scale(100, 100));
    CHECK_EQ(2, DosHud::hi_res_pixel_scale(1280, 720));
    CHECK_EQ(1, DosHud::hi_res_pixel_scale(320, 200));

    // The aim point: the middle of the view above the panel.
    const retroeng::Vec2 centre = DosHud::view_centre(320, 200);
    CHECK_EQ(160.0f, centre.x);
    CHECK_EQ(80.0f, centre.y);
    const retroeng::Vec2 modern_centre =
        DosHud::view_centre(320, 200, HudStyle::Modern);
    CHECK_EQ(160.0f, modern_centre.x);
    CHECK_EQ(100.0f, modern_centre.y);
    const retroeng::Vec2 big = DosHud::view_centre(1280, 720);
    CHECK_EQ(640.0f, big.x);
    CHECK_EQ(280.0f, big.y);
    CHECK_EQ(160, DosHud::panel_pixels(1280, 720));
    CHECK_EQ(0, DosHud::panel_pixels(1280, 720, HudStyle::Modern));

    // The vehicle reticle is vectors wherever the 640 x 480 art is, but in the
    // low set's CLASSIC HUD.
    CHECK(DosHud::reticle_draw_for(HudArtSet::HiRes, HudStyle::Classic,
                                   HiresArt::Present) ==
          ReticleDraw::Vectors);
    CHECK(DosHud::reticle_draw_for(HudArtSet::LowRes, HudStyle::Modern,
                                   HiresArt::Present) ==
          ReticleDraw::Vectors);
    CHECK(DosHud::reticle_draw_for(HudArtSet::LowRes, HudStyle::Classic,
                                   HiresArt::Present) ==
          ReticleDraw::ScaledArt);
    CHECK(DosHud::reticle_draw_for(HudArtSet::HiRes, HudStyle::Classic,
                                   HiresArt::Missing) ==
          ReticleDraw::ScaledArt);
    CHECK(DosHud::reticle_draw_for(HudArtSet::LowRes, HudStyle::Modern,
                                   HiresArt::Missing) ==
          ReticleDraw::ScaledArt);
}

void test_ui_metrics() {
    using UiMetrics = skynet::hud::UiMetrics;

    // 1X and AUTO on an unknown screen set no minimum.
    CHECK(near(UiMetrics::px_per_mm(0, 0.0f, UiScale::X1), 0.0f));
    CHECK(near(UiMetrics::px_per_mm(0, 0.0f, UiScale::Auto), 0.0f));

    // 1080 px across 60 mm: 18 px/mm; 2X doubles it.
    CHECK(near(UiMetrics::px_per_mm(1080, 60.0f, UiScale::Auto), 18.0f));
    CHECK(near(UiMetrics::px_per_mm(1080, 60.0f, UiScale::X1_5), 27.0f));
    CHECK(near(UiMetrics::px_per_mm(1080, 60.0f, UiScale::X2), 36.0f));

    // A 12-pixel line at 18 px/mm is at least 2.5 mm: 4 pixels.
    CHECK_EQ(4, UiMetrics::text_pixel(1, 12, 18.0f));
    CHECK_EQ(1, UiMetrics::text_pixel(1, 12, 0.0f));
    CHECK_EQ(3, UiMetrics::text_pixel(3, 12, 0.0f));

    // 1080 lines: a 1-pixel console unit, in canvas units.
    const float console = UiMetrics::console_pixel(1080, 12, 0.0f);
    CHECK(near(console, 1.0f * 360.0f / 1080.0f));

    // Narrower than 4:3 sees more down; 4:3 and wider keep the field.
    constexpr float pi = 3.14159265358979323846f;
    const float wide = 70.0f * pi / 180.0f;
    CHECK(near(UiMetrics::fov_y(wide, 16.0f / 9.0f), wide));
    CHECK(UiMetrics::fov_y(wide, 1.0f) > wide);
    CHECK(near(UiMetrics::fov_y(wide, 0.0f), wide));

    CHECK_EQ(std::string("AUTO"), std::string(ui_scale_name(UiScale::Auto)));
    CHECK_EQ(std::string("1.5X"), std::string(ui_scale_name(UiScale::X1_5)));
}

}  // namespace

TEST_SUITE("hud") {

TEST_CASE("hud: test state and format") {
    test_state_and_format();
}

TEST_CASE("hud: test text layout") {
    test_text_layout();
}

TEST_CASE("hud: test status queue") {
    test_status_queue();
}

TEST_CASE("hud: test modern layout") {
    test_modern_layout();
}

TEST_CASE("hud: test reticle shape") {
    test_reticle_shape();
}

TEST_CASE("hud: test location names") {
    test_location_names();
}

TEST_CASE("hud: test message box") {
    test_message_box();
}

TEST_CASE("hud: test hud font") {
    test_hud_font();
}

TEST_CASE("hud: test end banner and dos statics") {
    test_end_banner_and_dos_statics();
}

TEST_CASE("hud: test ui metrics") {
    test_ui_metrics();
}

}  // TEST_SUITE

}  // namespace skynet_tests
