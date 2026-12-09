#include "editor/mcp_calls.h"

#include <optional>
#include <stdexcept>
#include <utility>

#include "retroeng/core/json.h"
#include "retroeng/editor/undo_stack.h"
#include "editor/editor_session.h"
#include "editor/mcp_args.h"
#include "editor/mcp_text.h"
#include "editor/mission_opener.h"
#include "editor/save_slot.h"
#include "editor/shown_level.h"

namespace skynet::editor {

using retroeng::JsonItem;
using retroeng::editor::McpResult;

McpCalls::McpCalls(EditorSession& session, ShownLevel& shown,
                   MissionOpener& opener, SaveSlot& save_slot)
    : session_(session),
      shown_(shown),
      opener_(opener),
      save_slot_(save_slot) {}

McpResult McpCalls::edited(const std::function<JsonItem()>& edit) {
    retroeng::editor::UndoStack* const before = &session_.history();
    before->end_merge();
    const int steps = before->undo_count();
    JsonItem result = edit();
    session_.history().end_merge();
    const bool changed = &session_.history() != before ||
                         session_.history().undo_count() != steps;
    result.add("changed", changed);
    if (changed) {
        const std::optional<std::string> label =
            session_.history().undo_label();
        if (label) {
            result.add("undo", *label);
        }
    }
    return McpResult::json(std::move(result));
}

JsonItem McpCalls::said(const std::string& message) {
    JsonItem item = JsonItem::new_object();
    item.add("result", message);
    return item;
}

std::string McpCalls::layer(const JsonItem& a) {
    std::optional<std::string> instance = mcp_args::opt_text(a, "instance");
    if (!instance) {
        instance = shown_.instance();
    }
    if (!instance) {
        throw std::runtime_error("No level shown: mission_open first");
    }
    if (!shown_.instance() || *shown_.instance() != *instance) {
        if (!opener_.show(*instance)) {
            throw std::runtime_error("No instance " + *instance +
                                     " in the mission (map_list)");
        }
    }
    const std::optional<std::string> layer = session_.layer_of(*instance);
    if (!layer) {
        throw std::runtime_error(*instance + " has no editable layer");
    }
    return *layer;
}

void McpCalls::use_save_mod(const std::string& mod) {
    const std::string name = mcp_text::trimmed(mod);
    std::string error;
    if (!save_slot_.folder_of(name, error)) {
        throw std::runtime_error(error);
    }
    save_slot_.set_name(name);
}

}  // namespace skynet::editor
