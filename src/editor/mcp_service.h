#pragma once

// The MCP server the editor serves on localhost (--mcp, or Preferences; Port of
// SkyNet.Edit/EditorApp.Mcp.cs): started and stopped as the setting asks, its
// calls run once a frame.

#include <memory>
#include <optional>
#include <string>

namespace retroeng::commands {
class CommandRegistry;
}
namespace retroeng::editor {
class McpServer;
}

namespace skynet::editor {

class EditorAssets;
class EditorPrefs;
class EditorSession;
class EditorWindow;
class McpPlayTest;
class McpShots;
class McpTools;
class PrefsFile;
struct EditorOptions;

class McpService {
public:
    McpService(const EditorOptions& options, PrefsFile& prefs_file,
               EditorSession& session, EditorWindow& window,
               EditorAssets& assets,
               retroeng::commands::CommandRegistry& commands, McpTools& tools,
               McpPlayTest& play_test, McpShots& shots);
    ~McpService();

    McpService(const McpService&) = delete;
    McpService& operator=(const McpService&) = delete;

    /// " | MCP http://127.0.0.1:PORT/mcp" for the status bar; empty: off.
    std::string status() const;

    /// Once a frame (main thread): the server follows the setting, then runs
    /// the calls waiting.
    void frame();

    /// Preferences > AI agents (MCP).
    void settings_rows(EditorPrefs& p);

    /// The editor ends: the server stops, the calls waiting are let go.
    void close();

private:
    /// On when the setting or --mcp asks; started again when the port changes.
    void follow_setting();
    void start(int port);
    void stop();

    const EditorOptions& options_;
    PrefsFile& prefs_file_;
    EditorSession& session_;
    EditorWindow& window_;
    EditorAssets& assets_;
    retroeng::commands::CommandRegistry& commands_;
    McpTools& tools_;
    McpPlayTest& play_test_;
    McpShots& shots_;

    std::unique_ptr<retroeng::editor::McpServer> server_;
    /// The port the running server was asked for; a port that failed is not
    /// tried again until the setting changes.
    int port_ = 0;
    std::optional<int> failed_port_;
};

}  // namespace skynet::editor
