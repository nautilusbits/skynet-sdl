#pragma once

// Adds the editor's MCP tools to a server and, for --script's tool step, to the
// map it runs them from.

#include <chrono>
#include <functional>
#include <future>
#include <map>
#include <string>
#include <vector>

#include "retroeng/editor/mcp_result.h"
#include "editor/mcp_args.h"

namespace retroeng {
class JsonItem;
}
namespace retroeng::editor {
class McpServer;
}

namespace skynet::editor {

class McpRegistrar {
public:
    /// A tool run in-process, its answer dropped.
    using ScriptTool = std::function<void(const retroeng::JsonItem&)>;
    using Run =
        std::function<retroeng::editor::McpResult(const retroeng::JsonItem&)>;
    using RunLater = std::function<std::future<retroeng::editor::McpResult>(
        const retroeng::JsonItem&)>;

    McpRegistrar(retroeng::editor::McpServer& server,
                 std::map<std::string, ScriptTool>& scripts)
        : server_(server), scripts_(scripts) {}

    /// Adds a typed tool whose expected failures (a bad argument, an edit that
    /// does not fit) answer as errors; --script's tool step runs it too.
    void tool(const std::string& name, const std::string& description,
              const std::vector<McpArg>& args, Run run);

    /// Adds a deferred tool: run starts on main, the agent is answered when its
    /// task ends.
    void tool_later(const std::string& name, const std::string& description,
                    const std::vector<McpArg>& args, RunLater run,
                    std::chrono::milliseconds timeout);

private:
    retroeng::editor::McpServer& server_;
    std::map<std::string, ScriptTool>& scripts_;
};

}  // namespace skynet::editor
