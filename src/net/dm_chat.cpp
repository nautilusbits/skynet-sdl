#include "net/dm_chat.h"

#include <algorithm>
#include <cstddef>
#include <utility>

#include "net/dm_protocol.h"
#include "retroeng/core/log.h"

namespace skynet::net {

void DmChat::add(std::string text, double now) {
    lines_.push_back(Line{std::move(text),
                          retroeng::Vec4{1.0f, 1.0f, 1.0f, 1.0f},
                          now + chat_seconds});
    while (static_cast<int>(lines_.size()) > chat_lines) {
        lines_.erase(lines_.begin());
    }
    retroeng::Log::info("Net", lines_.back().text);
}

void DmChat::expire(double now) {
    lines_.erase(std::remove_if(lines_.begin(), lines_.end(),
                                [now](const Line& line) {
                                    return now >= line.until;
                                }),
                 lines_.end());
}

void DmChat::open() {
    open_ = true;
    text_.clear();
}

void DmChat::close() {
    open_ = false;
    text_.clear();
}

void DmChat::type(std::string_view typed) {
    if (!open_ || typed.empty()) {
        return;
    }
    text_ += typed;
    if (static_cast<int>(text_.size()) > DmProtocol::max_chat_length) {
        text_.resize(DmProtocol::max_chat_length);
    }
}

void DmChat::erase() {
    if (open_ && !text_.empty()) {
        text_.pop_back();
    }
}

}  // namespace skynet::net
