#pragma once

// The MCP playtest tool's run: the shown instance played headless, ticked a
// slice a frame, its report answered at the end.

#include <cstdint>
#include <future>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "retroeng/editor/mcp_result.h"

namespace skynet::editor {

class EditorSession;
class LevelTerrain;
class PreviewPlayer;
class PreviewSession;
class ShownLevel;

/// Whether the soldier walks forward the whole time.
enum class PlayTestWalk { Stand, Forward };

class McpPlayTest {
public:
    McpPlayTest(EditorSession& session, ShownLevel& shown,
                PreviewPlayer& preview, LevelTerrain& terrain);
    ~McpPlayTest();

    McpPlayTest(const McpPlayTest&) = delete;
    McpPlayTest& operator=(const McpPlayTest&) = delete;

    /// Why none can start now; null: one can.
    std::optional<std::string> refusal() const;

    /// Starts the play-test of `seconds` game seconds (clamped); step() ticks
    /// it and answers when they are played.
    std::future<retroeng::editor::McpResult> start(float seconds,
                                                   PlayTestWalk walk);

    /// Once a frame: the play-test's ticks for one slice; after the last, its
    /// report.
    void step();

    /// The play-test ends: its session goes (maps load as the editor reads them
    /// again); an unanswered call is cancelled.
    void end();

private:
    struct Run;

    EditorSession& session_;
    ShownLevel& shown_;
    PreviewPlayer& preview_;
    LevelTerrain& terrain_;
    std::unique_ptr<Run> run_;
};

}  // namespace skynet::editor
