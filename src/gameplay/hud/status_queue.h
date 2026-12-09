#pragma once

// Port of SkyNet.Game/Hud/StatusQueue.cs: the top-left status lines, DOS's
// queue at 0x51600 (SKYNET.EXE v1.01, FUN_0012f8f7 / FUN_0012f953).
//
// A push takes the first entry that is not live, so the list holds at most 21
// entries; when all 21 are live the new line is dropped. At most 39 characters
// are kept. A line is gone once 210 ticks of the 70 Hz clock (3 s) have passed.

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace skynet::hud {

/// One queued line: its text, the palette index it was queued with and the
/// seconds it has left.
struct StatusEntry {
    std::string text;
    std::uint8_t colour = 0;
    float left = 0.0f;
};

class StatusQueue {
public:
    /// Ticks of the 70 Hz clock a line shows (FUN_0012f953: 0xd2).
    static constexpr int life_ticks = 210;
    static constexpr float clock_hz = 70.0f;
    static constexpr float default_seconds =
        static_cast<float>(life_ticks) / clock_hz;

    /// Entries of the 0x51600 list (0x519b0 is the last start a push accepts).
    static constexpr int capacity = 21;

    /// Characters FUN_0012f8f7 copies (0x27).
    static constexpr int max_chars = 39;

    /// The colour most lines are queued with: pickups, cheats, "YOU ENTERED
    /// ...".
    static constexpr std::uint8_t white_colour = 0xB3;

    /// Network events (player joined/left/died/in a jeep).
    static constexpr std::uint8_t network_colour = 0x0C;

    /// Asides: "OW!", "I DONT THINK SO !", the joystick camera, cheat
    /// validation.
    static constexpr std::uint8_t aside_colour = 0x08;

    /// Queues a line (FUN_0012f8f7); false when all capacity entries are live
    /// and DOS would drop it.
    bool push(std::string_view text, std::uint8_t colour = white_colour,
              float seconds = default_seconds);

    /// Ages the lines; one is gone once its time is used up (210 ticks in
    /// DOS).
    void tick(float seconds);

    /// A level start (FUN_0012f745 writes -1 to the first entry).
    void clear() { lines_.clear(); }

    /// The lines showing, oldest (top) first.
    std::vector<std::string> lines() const {
        std::vector<std::string> out;
        out.reserve(lines_.size());
        for (const StatusEntry& line : lines_) {
            out.push_back(line.text);
        }
        return out;
    }

    /// The lines showing with the palette index each was queued with, oldest
    /// first.
    const std::vector<StatusEntry>& entries() const { return lines_; }

    int count() const { return static_cast<int>(lines_.size()); }

    /// The y of status line `index` (FUN_0012f953): from 3, each line the
    /// font's height + 2 below the last; the text at x 4.
    static int line_y(int index, int line_height) {
        return 3 + index * (line_height + 2);
    }

    static constexpr int line_x = 4;

private:
    std::vector<StatusEntry> lines_;
};

}  // namespace skynet::hud
