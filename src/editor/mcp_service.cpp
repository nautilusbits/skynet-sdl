#include "editor/mcp_service.h"

#include <algorithm>
#include <chrono>
#include <exception>
#include <utility>

#include <imgui.h>

#include "retroeng/core/log.h"
#include "retroeng/editor/mcp_server.h"
#include "retroeng/editor/tool_errors.h"
#include "retroeng/editor/undo_stack.h"
#include "editor/editor_assets.h"
#include "editor/help_tips.h"
#include "editor/editor_options.h"
#include "editor/editor_prefs.h"
#include "editor/editor_session.h"
#include "editor/editor_window.h"
#include "editor/mcp_play_test.h"
#include "editor/mcp_shots.h"
#include "editor/mcp_tools.h"
#include "editor/prefs_file.h"

namespace skynet::editor {

using retroeng::editor::McpServer;

McpService::McpService(const EditorOptions& options, PrefsFile& prefs_file,
                       EditorSession& session, EditorWindow& window,
                       EditorAssets& assets,
                       retroeng::commands::CommandRegistry& commands,
                       McpTools& tools, McpPlayTest& play_test, McpShots& shots)
    : options_(options),
      prefs_file_(prefs_file),
      session_(session),
      window_(window),
      assets_(assets),
      commands_(commands),
      tools_(tools),
      play_test_(play_test),
      shots_(shots) {}

McpService::~McpService() = default;

std::string McpService::status() const {
    if (server_) {
        if (const std::optional<std::string> url = server_->url()) {
            return " | MCP " + *url;
        }
    }
    return {};
}

void McpService::frame() {
    follow_setting();
    if (!server_) {
        return;
    }
    play_test_.step();
    server_->pump();
}

void McpService::settings_rows(EditorPrefs& p) {
    ImGui::SeparatorText("AI agents (MCP)");
    help_tips::item(HelpPanel::Preferences, "AI agents (MCP)");
    bool on = p.mcp;
    int port = p.mcp_port;
    bool changed = ImGui::Checkbox(
        help_texts::label(HelpPanel::Preferences,
                          "Serve the editor's tools on localhost"),
        &on);
    help_tips::item(HelpPanel::Preferences,
                    "Serve the editor's tools on localhost");
    if (ImGui::InputInt("Port (0: any free)", &port)) {
        changed = true;
    }
    help_tips::item(HelpPanel::Preferences, "Port (0: any free)");
    if (changed) {
        p.mcp = on;
        p.mcp_port = std::clamp(port, 0, 65535);
        prefs_file_.mark();
    }

    const std::optional<std::string> url =
        server_ ? server_->url() : std::nullopt;
    const std::string state =
        url ? "Listening: claude mcp add --transport http skynet-edit " + *url
            : (options_.mcp ? std::string("--mcp: starting")
                            : std::string("Off"));
    ImGui::TextDisabled("%s", state.c_str());
}

void McpService::close() {
    stop();
    shots_.drop();
}

void McpService::follow_setting() {
    const EditorPrefs& prefs = prefs_file_.prefs();
    // A check run serves only when its command line asks (--mcp).
    const bool check = options_.check_ids || options_.check_missions ||
                       options_.cycle_missions.has_value();
    const bool wanted = options_.mcp || (prefs.mcp && !check);
    if (!wanted) {
        stop();
        failed_port_.reset();
        return;
    }

    const int port = options_.mcp_port ? *options_.mcp_port : prefs.mcp_port;
    if (server_ && port == port_) {
        return;
    }
    if (failed_port_ && *failed_port_ == port) {
        return;
    }
    stop();
    start(port);
}

void McpService::start(int port) {
    // The asset and table commands are registered with the Assets panel's
    // model: made now.
    assets_.ready();

    // Undo and redo are the server's, on the open mission's stack; a tool's bug
    // answers as a tool error (logged). A typed call waits 2 minutes for the
    // main thread (a play-test or a mission opening takes seconds).
    auto server = std::make_unique<McpServer>(
        [this]() -> retroeng::editor::UndoStack* {
            return &session_.history();
        },
        &commands_, window_.renderer());
    server->set_timeout(std::chrono::minutes(2));
    server->set_tool_errors(retroeng::editor::ToolErrors::Report);
    tools_.add_to(*server);

    try {
        const std::optional<std::string> url = server->start(port);
        const std::string address = url.value_or(std::string());
        server_ = std::move(server);
        port_ = port;
        failed_port_.reset();
        retroeng::Log::info("Edit", "MCP: " + address +
                                        " (claude mcp add --transport http "
                                        "skynet-edit " +
                                        address + ")");
    } catch (const std::exception& e) {
        server_.reset();
        failed_port_ = port;
        retroeng::Log::error("Edit", "MCP: port " + std::to_string(port) +
                                         " does not open (" + e.what() +
                                         "); Preferences picks another");
    }
}

void McpService::stop() {
    play_test_.end();
    if (server_) {
        server_->dispose();
        server_.reset();
    }
    // The shots waiting are answered by the next frame (the Viewport's
    // picture is still there); they are not dropped.
}

}  // namespace skynet::editor
