#include "editor/mcp_session_tools.h"

#include <chrono>
#include <optional>
#include <string>
#include <utility>

#include "retroeng/core/json.h"
#include "editor/editor_session.h"
#include "editor/editor_tables.h"
#include "editor/mcp_args.h"
#include "editor/mcp_calls.h"
#include "editor/mcp_play_test.h"
#include "editor/mcp_registrar.h"
#include "editor/mcp_shots.h"
#include "editor/mcp_text.h"
#include "editor/mission_save.h"
#include "editor/save_slot.h"
#include "editor/tables_window.h"

namespace skynet::editor {

namespace {

using mcp_args::flag;
using mcp_args::opt_float;
using mcp_args::opt_text;
using mcp_args::text;
using mcp_text::iequals;
using mcp_text::trimmed;
using retroeng::JsonItem;
using retroeng::editor::McpResult;

std::future<McpResult> ready_error(std::string message) {
    std::promise<McpResult> promise;
    promise.set_value(McpResult::error(std::move(message)));
    return promise.get_future();
}

}  // namespace

McpSessionTools::McpSessionTools(EditorSession& session, SaveSlot& save_slot,
                                 MissionSave& save, EditorTables& tables,
                                 McpCalls& calls, McpPlayTest& play_test,
                                 McpShots& shots)
    : session_(session),
      save_slot_(save_slot),
      save_(save),
      tables_(tables),
      calls_(calls),
      play_test_(play_test),
      shots_(shots) {}

void McpSessionTools::add_to(McpRegistrar& to) {
    to.tool("save_target",
            "Sets the folder mod (mods/<name>/) that save, new maps and table "
            "edits go to, as File > Save As picks it, without writing. Pick it "
            "before editing tables: a table's rows are read for one mod.",
            {{"mod", "string", "a folder mod's name (not a system or ZIP mod)",
              true}},
            [this](const JsonItem& a) { return save_target(a); });

    to.tool(
        "save",
        "File > Save: the mission's layers, terrains and changed tables into "
        "the save mod (save_target, or mod here), then mounted on top.",
        {{"mod", "string",
          "the folder mod to save to (default the current save mod)", false},
         {"all", "boolean",
          "every non-empty layer, not only the changed ones (default: true "
          "when mod names another mod)",
          false}},
        [this](const JsonItem& a) { return save(a); });

    to.tool_later(
        "playtest",
        "Plays the shown instance headless in the game's own session for some "
        "game seconds (the edits as they are, unsaved ones too) and reports "
        "what happened: phase, health, robots, objectives, the session's log. "
        "The editor goes on while it plays.",
        {{"seconds", "number", "game seconds to run (default 3, at most 120)",
          false},
         {"walk", "boolean", "the soldier walks forward the whole time", false},
         {"instance", "string",
          "the mission instance (default the shown one; another is shown "
          "first)",
          false}},
        [this](const JsonItem& a) { return play(a); }, std::chrono::minutes(5));

    to.tool_later(
        "screenshot",
        "The 3D view as the Viewport window shows it (the next frame), as a "
        "PNG.",
        {}, [this](const JsonItem&) { return screenshot(); },
        std::chrono::minutes(2));
}

McpResult McpSessionTools::save_target(const JsonItem& a) {
    const std::string name = trimmed(text(a, "mod"));
    std::string error;
    const std::optional<std::string> folder = save_slot_.folder_of(name, error);
    if (!folder) {
        return McpResult::error(error);
    }
    save_slot_.set_name(name);
    JsonItem item = JsonItem::new_object();
    item.add("mod", name);
    item.add("folder", *folder);
    return McpResult::json(std::move(item));
}

McpResult McpSessionTools::save(const JsonItem& a) {
    const std::optional<std::string> mod = opt_text(a, "mod");
    const bool other =
        mod.has_value() &&
        (!save_slot_.name() || !iequals(trimmed(*mod), *save_slot_.name()));
    if (mod) {
        const std::string name = trimmed(*mod);
        std::string error;
        const std::optional<std::string> folder =
            save_slot_.folder_of(name, error);
        if (!folder) {
            return McpResult::error(error);
        }
        save_slot_.set_name(name);
    }
    if (!save_slot_.name() || session_.doc() == nullptr) {
        return McpResult::error(
            session_.doc() == nullptr
                ? "Nothing open to save"
                : "No save mod: pass mod (a folder mod's name) or call "
                  "save_target");
    }

    // As File > Save: the tables first, then the layers and terrains.
    const std::string tables = tables_.window() && tables_.window()->dirty()
                                   ? tables_.window()->save()
                                   : std::string(
                                         "Tables: nothing "
                                         "changed");
    bool all = other;
    if (const JsonItem* value = a.opt("all")) {
        all = value->as_bool();
    }
    if (!save_.save_to(*save_slot_.name(), all)) {
        return McpResult::error("Not saved to " + *save_slot_.name() +
                                " (see the log)");
    }
    JsonItem item = JsonItem::new_object();
    item.add("mod", *save_slot_.name());
    item.add("folder", JsonItem::string_value(save_slot_.folder()));
    item.add("tables", tables);
    item.add("dirty", session_.is_dirty());
    return McpResult::json(std::move(item));
}

std::future<McpResult> McpSessionTools::play(const JsonItem& a) {
    if (const std::optional<std::string> busy = play_test_.refusal()) {
        return ready_error(*busy);
    }
    (void)calls_.layer(a);

    float seconds = 3.0f;
    if (const std::optional<float> wanted = opt_float(a, "seconds")) {
        seconds = *wanted;
    }
    return play_test_.start(
        seconds, flag(a, "walk") ? PlayTestWalk::Forward : PlayTestWalk::Stand);
}

std::future<McpResult> McpSessionTools::screenshot() {
    return shots_.ask();
}

}  // namespace skynet::editor
