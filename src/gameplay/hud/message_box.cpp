#include "gameplay/hud/message_box.h"

#include <algorithm>
#include <utility>

namespace skynet::hud {

MessageBox::MessageBox(Advance advance) : advance_(std::move(advance)) {}

void MessageBox::set_layout(Advance advance, int wrap_width, int line_count) {
    advance_ = std::move(advance);
    wrap_width_ = wrap_width;
    line_count_ = std::max(1, line_count);
    if (stream_.empty()) {
        return;
    }

    int typed_chars = 0;
    for (std::size_t i = 0; i < at_ && i < stream_.size(); ++i) {
        if (stream_[i] != '\r' && stream_[i] != '\n') {
            ++typed_chars;
        }
    }

    start(text_, false);
    int n = 0;
    while (at_ < stream_.size() && n < typed_chars) {
        if (stream_[at_] != '\r' && stream_[at_] != '\n') {
            ++n;
        }
        type(stream_[at_]);
        ++at_;
    }
}

void MessageBox::show_objective(std::string_view text, bool play_sound) {
    if (text.size() > 2) {
        start(text, play_sound);
    }
}

void MessageBox::start(std::string_view text, bool play_sound) {
    text_.assign(text);
    stream_ = wrap(text_, advance_, wrap_width_);
    at_ = 0;
    accumulated_ = 0.0f;
    lines_.clear();
    lines_.emplace_back();
    typed_.clear();
    typed_.emplace_back();
    if (play_sound && sound_requested) {
        sound_requested(sound_id);
    }
}

void MessageBox::clear() {
    text_.clear();
    stream_.clear();
    at_ = 0;
    accumulated_ = 0.0f;
    lines_.clear();
    typed_.clear();
}

bool MessageBox::tick(float seconds) {
    if (at_ >= stream_.size()) {
        return false;
    }

    accumulated_ += seconds * chars_per_second;
    bool changed = false;
    while (accumulated_ >= 1.0f && at_ < stream_.size()) {
        accumulated_ -= 1.0f;
        type(stream_[at_]);
        ++at_;
        changed = true;
    }

    return changed;
}

void MessageBox::type(char c) {
    if (c == '\r') {
        return;
    }

    if (c == '\n') {
        typed_.emplace_back();
        lines_.emplace_back();
        if (static_cast<int>(lines_.size()) > line_count_) {
            lines_.erase(lines_.begin());
        }
        return;
    }

    lines_.back().push_back(c);
    typed_.back().push_back(c);
}

void MessageBox::finish() {
    tick(static_cast<float>(stream_.size() - at_ + 1) / chars_per_second);
}

}  // namespace skynet::hud
