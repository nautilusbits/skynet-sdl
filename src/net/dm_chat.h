#pragma once

// The chat: the log and the line being typed.

#include <string>
#include <string_view>
#include <vector>

#include "retroeng/core/math.h"

namespace skynet::net {

class DmChat {
public:
    /// dm_game.gd: six chat lines for ten seconds.
    static constexpr int chat_lines = 6;
    static constexpr double chat_seconds = 10.0;

    /// A line of the chat, and when it goes.
    struct Line {
        std::string text;
        retroeng::Vec4 colour;
        double until = 0.0;
    };

    /// The chat log, oldest first.
    const std::vector<Line>& lines() const { return lines_; }
    void add(std::string text, double now);
    /// The lines whose time is over go.
    void expire(double now);

    /// The chat line is being typed (T or ENTER opened it).
    bool is_open() const { return open_; }
    /// The chat line as typed so far.
    const std::string& text() const { return text_; }
    void open();
    void close();
    /// Typed text into the open line (capped at
    /// DmProtocol::max_chat_length).
    void type(std::string_view typed);
    void erase();

private:
    std::vector<Line> lines_;
    bool open_ = false;
    std::string text_;
};

}  // namespace skynet::net
