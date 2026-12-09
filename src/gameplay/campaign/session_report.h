#pragma once

// Where a session's lines go: its presenter (SessionListener) and the console.

#include <functional>
#include <string>

#include "gameplay/campaign/session_listener.h"

namespace skynet::campaign {

class SessionReport {
public:
    /// A console line (map changes, objectives).
    using Logger = std::function<void(const std::string& line)>;

    /// `logger` (null: silent) must outlive the report.
    explicit SessionReport(const Logger& logger) : logger_(logger) {}

    SessionListener* listener() const noexcept { return listener_; }
    void set_listener(SessionListener* listener) noexcept {
        listener_ = listener;
    }

    void log(const std::string& line) const {
        if (logger_) {
            logger_(line);
        }
    }

    /// The top-left status line.
    void status(const std::string& text) const {
        if (listener_ != nullptr) {
            listener_->status(text);
        }
    }

private:
    const Logger& logger_;
    SessionListener* listener_ = nullptr;
};

}  // namespace skynet::campaign
