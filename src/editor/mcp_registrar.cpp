#include "editor/mcp_registrar.h"

#include <exception>
#include <utility>

#include "retroeng/core/json.h"
#include "retroeng/editor/mcp_server.h"

namespace skynet::editor {

using retroeng::JsonItem;
using retroeng::editor::McpResult;

namespace {

McpResult guarded(const JsonItem& args, const McpRegistrar::Run& run) {
    try {
        return run(args);
    } catch (const std::exception& e) {
        return McpResult::error(e.what());
    } catch (...) {
        return McpResult::error("failed");
    }
}

std::future<McpResult> ready_error(std::string message) {
    std::promise<McpResult> promise;
    promise.set_value(McpResult::error(std::move(message)));
    return promise.get_future();
}

std::future<McpResult> guarded_later(const JsonItem& args,
                                     const McpRegistrar::RunLater& run) {
    try {
        return run(args);
    } catch (const std::exception& e) {
        return ready_error(e.what());
    } catch (...) {
        return ready_error("failed");
    }
}

}  // namespace

void McpRegistrar::tool(const std::string& name, const std::string& description,
                        const std::vector<McpArg>& args, Run run) {
    server_.add(name, description, mcp_args::schema(args),
                [run](const JsonItem& a) { return guarded(a, run); });
    scripts_[name] = [run](const JsonItem& a) { (void)guarded(a, run); };
}

void McpRegistrar::tool_later(const std::string& name,
                              const std::string& description,
                              const std::vector<McpArg>& args, RunLater run,
                              std::chrono::milliseconds timeout) {
    server_.add(
        name, description, mcp_args::schema(args),
        [run](const JsonItem& a) { return guarded_later(a, run); }, timeout);
}

}  // namespace skynet::editor
