#pragma once

// The status bar: mission, instance and map, look, camera, selection, modified,
// FPS, last log line; the versions in the right corner.

#include <string>
#include <vector>

namespace retroeng {
class LogRing;
}

namespace skynet::editor {

class EditorCamera;
class EditorSession;
class Selection;
class ShownLevel;
struct ViewChoices;

class StatusBar {
public:
    StatusBar(EditorSession& session, ShownLevel& shown, Selection& selection,
              EditorCamera& camera, const ViewChoices& view,
              retroeng::LogRing& ring);

    /// The status bar; the height it takes.
    float draw(float fps, const std::string& mcp);

private:
    /// The status bar's line: mission, instance and map, look, camera,
    /// selection, modified, FPS, last log line.
    std::string text(float fps, const std::string& mcp);

    EditorSession& session_;
    ShownLevel& shown_;
    Selection& selection_;
    EditorCamera& camera_;
    const ViewChoices& view_;
    retroeng::LogRing& ring_;
    /// The last log lines the status bar read.
    std::vector<std::string> last_line_;
};

}  // namespace skynet::editor
