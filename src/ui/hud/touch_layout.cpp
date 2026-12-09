// Port of SkyNet.Game/Hud/TouchLayout.cs.

#include "ui/hud/touch_layout.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstdlib>
#include <vector>

#include "retroeng/platform/touch_controls.h"

namespace skynet::hud {

namespace {

using retroeng::Vec2;
using retroeng::platform::TouchControls;
using retroeng::platform::TouchPlace;
using retroeng::platform::TouchSlot;

/// Offsets past this many buttons are a broken line.
constexpr float max_offset = 100.0f;
constexpr std::size_t fields = 5;
constexpr char separator = ',';

/// A float as C#'s float.ToString(InvariantCulture): the shortest text that
/// reads back the same ("1.3", "-2.5", "0").
std::string text_of(float value) {
    std::array<char, 32> buffer{};
    const std::to_chars_result result =
        std::to_chars(buffer.data(), buffer.data() + buffer.size(), value);
    return std::string(buffer.data(), result.ptr);
}

/// C#'s float.TryParse(NumberStyles.Float, InvariantCulture) for plain
/// numbers: spaces about it, a sign, a point, an exponent.
bool parse_float(std::string_view text, float& value) {
    const auto space = [](char c) { return c == ' ' || c == '\t'; };
    while (!text.empty() && space(text.front())) {
        text.remove_prefix(1);
    }
    while (!text.empty() && space(text.back())) {
        text.remove_suffix(1);
    }
    if (text.empty()) {
        return false;
    }

    // Only digits, signs, a point and an exponent: no hex, no words.
    for (char c : text) {
        const bool ok = (c >= '0' && c <= '9') || c == '+' || c == '-' ||
                        c == '.' || c == 'e' || c == 'E';
        if (!ok) {
            return false;
        }
    }

    const std::string copy(text);
    char* end = nullptr;
    const double parsed = std::strtod(copy.c_str(), &end);
    if (end != copy.c_str() + copy.size()) {
        return false;
    }

    value = static_cast<float>(parsed);
    return true;
}

/// A size alone ("1.3"), in range.
bool try_size(std::string_view text, float& size) {
    return parse_float(text, size) && size >= TouchLayout::min_size &&
           size <= TouchLayout::max_size;
}

bool try_parse(std::string_view text, TouchSpot& spot) {
    std::vector<std::string_view> parts;
    std::size_t start = 0;
    while (true) {
        const std::size_t at = text.find(separator, start);
        parts.push_back(text.substr(start, at - start));
        if (at == std::string_view::npos) {
            break;
        }
        start = at + 1;
    }
    if (parts.size() != fields) {
        return false;
    }

    std::array<float, fields> v{};
    for (std::size_t i = 0; i < fields; ++i) {
        if (!parse_float(parts[i], v[i]) || !std::isfinite(v[i])) {
            return false;
        }
    }

    // Anchors are screen fractions; offsets a few buttons; the size in range.
    const bool anchors = v[0] >= 0.0f && v[0] <= 1.0f && v[1] >= 0.0f &&
                         v[1] <= 1.0f;
    const bool offsets =
        std::fabs(v[2]) <= max_offset && std::fabs(v[3]) <= max_offset;
    const bool size =
        v[4] >= TouchLayout::min_size && v[4] <= TouchLayout::max_size;
    if (!anchors || !offsets || !size) {
        return false;
    }

    spot = TouchSpot{TouchPlace{Vec2{v[0], v[1]}, Vec2{v[2], v[3]}}, v[4]};
    return true;
}

std::string text_of(const TouchSpot& s) {
    const std::array<float, fields> v{s.place.anchor.x, s.place.anchor.y,
                                      s.place.offset.x, s.place.offset.y,
                                      s.size};
    std::string out;
    for (std::size_t i = 0; i < fields; ++i) {
        if (i > 0) {
            out += separator;
        }
        out += text_of(v[i]);
    }
    return out;
}

/// Two slots the same (C#'s record equality).
bool same(const TouchSlot& a, const TouchSlot& b) {
    return a.action == b.action && a.label == b.label &&
           a.column == b.column && a.row == b.row && a.edge == b.edge &&
           a.place == b.place && a.size == b.size && a.shape == b.shape &&
           a.aim == b.aim;
}

}  // namespace

TouchLayout::TouchLayout(const std::map<std::string, std::string>& saved) {
    for (const auto& [id, text] : saved) {
        TouchSpot spot;
        if (try_parse(text, spot)) {
            spots_[id] = spot;
            continue;
        }

        float size = 0.0f;
        if (try_size(text, size)) {
            sizes_[id] = size;
        }
    }
}

TouchSpot TouchLayout::grid(int column, int row) {
    const float margin = TouchControls::margin;
    const float step = 1.0f + margin;
    return TouchSpot{
        TouchPlace{Vec2{1.0f, 1.0f - TouchControls::radar_space},
                   Vec2{-(margin + 0.5f + static_cast<float>(column) * step),
                        -(0.5f + static_cast<float>(row) * step)}},
        1.0f};
}

TouchSpot TouchLayout::stick_default() {
    const float stick = TouchControls::stick_size;
    return TouchSpot{TouchPlace{Vec2{0.0f, 1.0f - TouchControls::radar_space},
                                Vec2{1.6f * stick, -1.3f * stick}},
                     1.0f};
}

TouchSpot TouchLayout::pause_default() {
    const float edge = TouchControls::margin + 0.5f;
    return TouchSpot{TouchPlace{Vec2{1.0f, 0.0f}, Vec2{-edge, edge}}, 1.0f};
}

std::optional<TouchPlace> TouchLayout::stick() const {
    const auto found = spots_.find(stick_id);
    if (found == spots_.end()) {
        return std::nullopt;
    }
    return found->second.place;
}

void TouchLayout::apply(retroeng::platform::ActionSet& actions,
                        TouchControls* touch) const {
    for (std::size_t i = 0; i < actions.touch().size(); ++i) {
        const TouchSlot s = actions.touch()[i];
        TouchSlot placed = slot(s.action, s.label, s.column, s.row);
        placed.edge = s.edge;
        placed.shape = s.shape;
        placed.aim = s.aim;
        if (!same(placed, s)) {
            actions.set_touch(static_cast<int>(i), std::move(placed));
        }
    }

    if (touch == nullptr) {
        return;
    }

    const TouchSpot stick_spot = spot_of(stick_id, stick_default());
    touch->fixed_stick = stick();
    touch->set_stick_scale(stick_spot.size);

    const auto pause = spots_.find(pause_id);
    const bool placed = pause != spots_.end();
    touch->pause_place =
        placed ? std::optional<TouchPlace>(pause->second.place) : std::nullopt;
    touch->pause_size = placed ? pause->second.size : 1.0f;
}

TouchSpot TouchLayout::spot_of(std::string_view id,
                               const TouchSpot& fallback) const {
    if (const auto spot = spots_.find(id); spot != spots_.end()) {
        return spot->second;
    }

    const auto size = sizes_.find(id);
    if (size == sizes_.end()) {
        return fallback;
    }
    TouchSpot sized = fallback;
    sized.size = size->second;
    return sized;
}

void TouchLayout::set(std::string_view id, const TouchSpot& spot) {
    if (const auto size = sizes_.find(id); size != sizes_.end()) {
        sizes_.erase(size);
    }
    spots_[std::string(id)] = spot;
}

void TouchLayout::resize(std::string_view id, float size) {
    sizes_[std::string(id)] = std::clamp(size, min_size, max_size);
}

void TouchLayout::reset() {
    spots_.clear();
    sizes_.clear();
}

bool TouchLayout::reset(std::string_view id) {
    bool removed = false;
    if (const auto spot = spots_.find(id); spot != spots_.end()) {
        spots_.erase(spot);
        removed = true;
    }
    if (const auto size = sizes_.find(id); size != sizes_.end()) {
        sizes_.erase(size);
        removed = true;
    }
    return removed;
}

TouchRoom TouchLayout::room(const TouchControls& touch, const Vec2& screen,
                            HudStyle style) {
    const int width = static_cast<int>(screen.x);
    const int height = static_cast<int>(screen.y);
    return TouchRoom{
        screen, touch.button_side(screen),
        static_cast<float>(height - panel_pixels(width, height, style))};
}

void TouchLayout::fit(const TouchRoom& room) {
    if (room.side <= 0.0f) {
        return;
    }

    for (auto& [id, spot] : spots_) {
        spot = spot_at(id, centre(spot, room.screen, room.side), spot.size,
                       room);
    }
}

TouchSlot TouchLayout::slot(int action, const std::string& label, int column,
                            int row) const {
    const TouchSpot spot = spot_of(label, grid(column, row));
    TouchSlot s;
    s.action = action;
    s.label = label;
    s.column = column;
    s.row = row;
    s.place = spot.place;
    s.size = spot.size;
    return s;
}

std::map<std::string, std::string> TouchLayout::save() const {
    std::map<std::string, std::string> saved;
    for (const auto& [id, spot] : spots_) {
        saved[id] = text_of(spot);
    }
    for (const auto& [id, size] : sizes_) {
        saved[id] = text_of(size);
    }
    return saved;
}

Vec2 TouchLayout::centre(const TouchSpot& spot, const Vec2& screen,
                         float side) {
    return spot.place.anchor * screen + spot.place.offset * side;
}

float TouchLayout::reach(std::string_view id, float size) {
    return id == stick_id ? TouchControls::stick_size * size : size / 2.0f;
}

TouchSpot TouchLayout::spot_at(std::string_view id, const Vec2& centre,
                               float size, const TouchRoom& room) {
    const Vec2 screen = room.screen;
    const float side = room.side;
    const float kept = std::clamp(size, min_size, max_size);
    const float half =
        std::min(reach(id, kept) * side, std::min(screen.x, screen.y) / 2.0f);
    const float floor =
        std::max(std::min(room.floor, screen.y) - half, half);
    const Vec2 at{std::clamp(centre.x, half, screen.x - half),
                  std::clamp(centre.y, half, floor)};

    const Vec2 anchor{at.x < screen.x / 2.0f ? 0.0f : 1.0f,
                      at.y < screen.y / 2.0f ? 0.0f : 1.0f};
    const Vec2 offset = (at - anchor * screen) / side;
    return TouchSpot{TouchPlace{anchor, offset}, kept};
}

}  // namespace skynet::hud
