#pragma once

// When the message box has typed its last line (flag 0x80 of [0x30a50]
// clears).

#include <functional>
#include <string>

namespace skynet::formats {
class GameData;
}

namespace skynet::campaign {

class MessageTyping {
public:
    /// `data` must outlive it.
    explicit MessageTyping(formats::GameData& data) : data_(data) {}

    /// A message starts typing at `clock`.
    void start(const std::string& text, float clock);
    bool done(float clock) const noexcept { return clock >= typed_at_; }
    void reset() noexcept { typed_at_ = 0.0f; }

private:
    formats::GameData& data_;
    float typed_at_ = 0.0f;
    /// The message font's advance, loaded with the first message.
    std::function<int(char)> advance_;
};

}  // namespace skynet::campaign
