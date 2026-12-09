#include "gameplay/hud/status_queue.h"

namespace skynet::hud {

bool StatusQueue::push(std::string_view text, std::uint8_t colour,
                       float seconds) {
    if (text.empty() || count() >= capacity) {
        return false;
    }

    if (text.size() > static_cast<std::size_t>(max_chars)) {
        text = text.substr(0, static_cast<std::size_t>(max_chars));
    }

    lines_.push_back(StatusEntry{std::string(text), colour, seconds});
    return true;
}

void StatusQueue::tick(float seconds) {
    for (int i = count() - 1; i >= 0; --i) {
        const float left = lines_[static_cast<std::size_t>(i)].left - seconds;
        if (left <= 1e-4f) {
            lines_.erase(lines_.begin() + i);
        } else {
            lines_[static_cast<std::size_t>(i)].left = left;
        }
    }
}

}  // namespace skynet::hud
