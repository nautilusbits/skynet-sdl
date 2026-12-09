#pragma once

// The Log panel: the last lines of the log.

#include <string>
#include <vector>

namespace retroeng {
class LogRing;
struct Vec2;
}  // namespace retroeng

namespace skynet::editor {

class EditorLayout;

class LogPanel {
public:
    LogPanel(retroeng::LogRing& ring, EditorLayout& layout);

    void draw(const retroeng::Vec2& at, const retroeng::Vec2& size);

private:
    retroeng::LogRing& ring_;
    EditorLayout& layout_;
    std::vector<std::string> log_lines_;
};

}  // namespace skynet::editor
