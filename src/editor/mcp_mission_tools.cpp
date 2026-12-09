#include "editor/mcp_mission_tools.h"

#include <cstdint>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "retroeng/core/json.h"
#include "retroeng/core/world_definition.h"
#include "retroeng/editor/mcp_result.h"
#include "assets/missions/mission_file.h"
#include "assets/missions/mission_table.h"
#include "editor/editor_camera.h"
#include "editor/editor_session.h"
#include "editor/editor_world.h"
#include "editor/mcp_args.h"
#include "editor/mcp_calls.h"
#include "editor/mcp_registrar.h"
#include "editor/mcp_text.h"
#include "editor/mission_browser.h"
#include "editor/mission_opener.h"
#include "editor/new_map.h"
#include "editor/new_map_windows.h"
#include "editor/new_mission.h"
#include "editor/save_slot.h"
#include "editor/shown_level.h"
#include "editor/unsaved_prompt.h"
#include "formats/bytes.h"
#include "formats/map_file.h"
#include "formats/map_writer.h"
#include "formats/net_level_list.h"

namespace skynet::editor {

namespace {

using mcp_args::flag;
using mcp_args::integer;
using mcp_args::opt_int;
using mcp_args::opt_text;
using mcp_args::text;
using mcp_args::words;
using mcp_text::pad3;
using mcp_text::trimmed;
using retroeng::JsonItem;
using retroeng::editor::McpResult;

std::string game_name(formats::GameKind game) {
    return missions::MissionFile::game_name(game);
}

JsonItem open_json(const OpenTarget& target) {
    JsonItem item = JsonItem::new_object();
    item.add("game", game_name(target.game));
    item.add("number", target.number);
    item.add("arena", target.arena);
    return item;
}

}  // namespace

McpMissionTools::McpMissionTools(EditorSession& session, ShownLevel& shown,
                                 EditorCamera& camera, SaveSlot& save_slot,
                                 MissionOpener& opener, UnsavedPrompt& prompt,
                                 MissionBrowser& missions,
                                 NewMapWindows& new_maps, McpCalls& calls)
    : session_(session),
      shown_(shown),
      camera_(camera),
      save_slot_(save_slot),
      opener_(opener),
      prompt_(prompt),
      missions_(missions),
      new_maps_(new_maps),
      calls_(calls) {}

void McpMissionTools::add_to(McpRegistrar& to) {
    to.tool("mission_list",
            "The missions (number, briefing title) and deathmatch arenas that "
            "open, and which is open.",
            {{"game", "string", "skynet or shock (default the data set shown)",
              false}},
            [this](const JsonItem& a) { return list_missions(a); });

    to.tool("mission_open",
            "Opens a mission (or an arena) at its start instance. Refused with "
            "unsaved edits unless discard.",
            {{"number", "integer", "mission number (an arena: its MAP number)",
              true},
             {"game", "string", "skynet or shock (default the data set shown)",
              false},
             {"arena", "boolean", "number is a deathmatch arena's map", false},
             {"instance", "string", "the instance shown first", false},
             {"discard", "boolean", "drop unsaved edits", false}},
            [this](const JsonItem& a) { return open_mission(a); });

    to.tool("mission_get",
            "The open mission: instances (id, map, layer), start, exit links, "
            "shown instance, camera, unsaved state, save mod, undo labels.",
            {}, [this](const JsonItem&) { return get_mission(); });

    to.tool(
        "map_list",
        "The open mission's instances with their maps: outdoor or not, entity "
        "count, which is shown.",
        {}, [this](const JsonItem&) { return list_maps(); });

    to.tool("map_open",
            "Shows an instance's map in the view (the entity tools then act on "
            "it).",
            {{"instance", "string", "instance id", true}},
            [this](const JsonItem& a) { return open_map(a); });

    to.tool(
        "map_new",
        "File > New Map: a new map in the save mod, added to the open mission "
        "as an instance (one undo step; the map's files stay) and shown.",
        {{"number", "integer", "MAP number (default the first free of 720-799)",
          false},
         {"setting", "string", "outdoor or interior (default outdoor)", false},
         {"ground", "string", "flat or generated (default flat)", false},
         {"mod", "string", "the save mod (default the current one)", false}},
        [this](const JsonItem& a) { return new_map(a); });

    to.tool("mission_new",
            "File > New Mission: a mission of new maps in the save mod, then "
            "opened.",
            {{"number", "integer",
              "mission number (default the first free of 20-99)", false},
             {"maps", "string[]",
              "each map's setting in play order: outdoor or interior (default "
              "one outdoor)",
              false},
             {"objective", "string", "the briefing's objective", false},
             {"mod", "string", "the save mod (default the current one)", false},
             {"discard", "boolean", "drop unsaved edits of the open mission",
              false}},
            [this](const JsonItem& a) { return new_mission(a); });
}

McpResult McpMissionTools::list_missions(const JsonItem& a) {
    const formats::GameKind game = game_of(a);
    formats::GameData* const data = session_.data_of(game);
    if (data == nullptr) {
        // C# interpolates the enum: "SkyNet" or "FutureShock".
        const char* const kind_name =
            game == formats::GameKind::FutureShock ? "FutureShock" : "SkyNet";
        throw std::runtime_error(std::string("No ") + kind_name +
                                 " data beside " + session_.data()->dir());
    }

    JsonItem missions = JsonItem::new_array();
    const missions::MissionTable table = missions::MissionTable::playable(game);
    for (const missions::Mission& mission : table.missions()) {
        JsonItem row = JsonItem::new_object();
        row.add("number", mission.number);
        row.add("title",
                trimmed(missions_.mission_label(game, mission.number)));
        missions.add(std::move(row));
    }

    JsonItem arenas = JsonItem::new_array();
    if (game == formats::GameKind::SkyNet) {
        std::vector<formats::NetLevel> levels;
        if (const std::optional<std::vector<std::uint8_t>> bytes =
                data->read_loose(formats::NetLevelList::file_name)) {
            levels = formats::NetLevelList::parse(formats::ByteSpan{*bytes});
        }
        if (levels.empty()) {
            levels = formats::NetLevelList::built_in();
        }
        for (const formats::NetLevel& level : levels) {
            JsonItem row = JsonItem::new_object();
            row.add("map", level.map);
            row.add("name", level.name);
            arenas.add(std::move(row));
        }
    }

    JsonItem result = JsonItem::new_object();
    result.add("game", game_name(game));
    result.add("open", session_.world() != nullptr && session_.doc() != nullptr
                           ? open_json(session_.current())
                           : JsonItem::null());
    result.add("missions", std::move(missions));
    result.add("arenas", std::move(arenas));
    return McpResult::json(std::move(result));
}

McpResult McpMissionTools::open_mission(const JsonItem& a) {
    if (session_.is_dirty() && !flag(a, "discard")) {
        return McpResult::error(
            "The open mission has unsaved edits: save first, or pass "
            "discard");
    }
    const formats::GameKind game = game_of(a);
    const int number = integer(a, "number");
    bool opened = false;
    if (game == session_.data()->game() || opener_.use_game(game)) {
        opened = flag(a, "arena")
                     ? opener_.open_arena(number)
                     : opener_.open(number, opt_text(a, "instance"));
    }
    if (!opened) {
        return McpResult::error(game_name(game) + " " + std::to_string(number) +
                                " does not open (see the log)");
    }
    return McpResult::json(mission_json());
}

McpResult McpMissionTools::get_mission() {
    return McpResult::json(mission_json());
}

McpResult McpMissionTools::list_maps() {
    if (session_.world() == nullptr) {
        throw std::runtime_error("Nothing open (mission_open)");
    }
    JsonItem instances = JsonItem::new_array();
    for (const retroeng::WorldInstance& instance :
         session_.world()->world().instances()) {
        JsonItem row = JsonItem::new_object();
        row.add("instance", instance.id);
        row.add("map", EditorWorld::map_of(instance));
        if (const formats::MapFile* map = session_.world()->map(instance.id)) {
            row.add("outdoor", map->is_outdoor());
            row.add("entities", static_cast<int>(map->entities().size()));
            row.add("shown",
                    shown_.instance() && *shown_.instance() == instance.id);
        } else {
            row.add("error", "does not load");
        }
        instances.add(std::move(row));
    }
    JsonItem result = JsonItem::new_object();
    result.add("instances", std::move(instances));
    return McpResult::json(std::move(result));
}

McpResult McpMissionTools::open_map(const JsonItem& a) {
    const std::string instance = text(a, "instance");
    if (!opener_.show(instance)) {
        throw std::runtime_error("No instance " + instance + " (map_list)");
    }
    return McpResult::json(mission_json());
}

McpResult McpMissionTools::new_map(const JsonItem& a) {
    if (const std::optional<std::string> mod = opt_text(a, "mod")) {
        calls_.use_save_mod(*mod);
    }
    NewMapSpec spec = new_maps_.map_settings();
    spec.number = opt_int(a, "number")
                      .value_or(NewMaps::first_free(new_maps_.taken_maps()));
    const std::optional<std::string> setting = opt_text(a, "setting");
    spec.setting = setting && *setting == "interior"
                       ? formats::MapSetting::Interior
                       : formats::MapSetting::Outdoor;
    const std::optional<std::string> ground = opt_text(a, "ground");
    spec.terrain = ground && *ground == "generated" ? TerrainStart::Generated
                                                    : TerrainStart::Flat;
    return calls_.edited([this, spec]() {
        if (const std::optional<std::string> error =
                new_maps_.create_map(spec, NewMapWindows::ShowAt::now)) {
            throw std::runtime_error(*error);
        }
        return McpCalls::said("MAP." + pad3(spec.number) + " made, shown as " +
                              shown_.instance().value_or(std::string()));
    });
}

McpResult McpMissionTools::new_mission(const JsonItem& a) {
    if (session_.is_dirty() && !flag(a, "discard")) {
        return McpResult::error(
            "The open mission has unsaved edits: save first, or pass "
            "discard");
    }
    if (const std::optional<std::string> mod = opt_text(a, "mod")) {
        calls_.use_save_mod(*mod);
    }
    std::vector<formats::MapSetting> settings;
    for (const std::string& map : words(a, "maps")) {
        settings.push_back(map == "interior" ? formats::MapSetting::Interior
                                             : formats::MapSetting::Outdoor);
    }
    if (settings.empty()) {
        settings.push_back(formats::MapSetting::Outdoor);
    }
    const int number =
        opt_int(a, "number")
            .value_or(NewMissions::first_free(new_maps_.taken_missions()));
    const std::string objective =
        opt_text(a, "objective").value_or(new_maps_.objective());
    if (const std::optional<std::string> error =
            new_maps_.create_mission(number, settings, objective)) {
        return McpResult::error(*error);
    }
    // Discarded edits: the open the unsaved-edits question waits for
    // is done now.
    if (const std::optional<OpenTarget> pending = prompt_.take_open()) {
        opener_.open_target(*pending);
    }
    return McpResult::json(mission_json());
}

formats::GameKind McpMissionTools::game_of(const JsonItem& a) {
    const std::optional<std::string> name = opt_text(a, "game");
    if (!name) {
        return session_.data()->game();
    }
    if (*name == "shock") {
        return formats::GameKind::FutureShock;
    }
    if (*name == "skynet") {
        return formats::GameKind::SkyNet;
    }
    throw std::runtime_error("game " + *name + ": skynet or shock");
}

JsonItem McpMissionTools::mission_json() {
    JsonItem result = JsonItem::new_object();
    const EditorWorld* const world = session_.world();
    if (world == nullptr || session_.doc() == nullptr) {
        result.add("open", JsonItem::null());
        return result;
    }
    result.add("open", open_json(session_.current()));
    result.add("shown", JsonItem::string_value(shown_.instance()));

    const retroeng::WorldStart start = world->world().start();
    JsonItem start_item = JsonItem::new_object();
    start_item.add("instance", start.instance);
    start_item.add("arrival", start.arrival);
    result.add("start", std::move(start_item));

    JsonItem instances = JsonItem::new_array();
    for (const retroeng::WorldInstance& instance : world->world().instances()) {
        JsonItem row = JsonItem::new_object();
        row.add("id", instance.id);
        row.add("map", EditorWorld::map_of(instance));
        row.add("layer", instance.layer);
        row.add("group", JsonItem::string_value(instance.group));
        instances.add(std::move(row));
    }
    result.add("instances", std::move(instances));

    JsonItem links = JsonItem::new_array();
    for (const retroeng::WorldLink& link : world->world().links()) {
        JsonItem row = JsonItem::new_object();
        row.add("from", link.from);
        row.add("source", link.source);
        row.add("to", JsonItem::string_value(link.to));
        row.add("back", link.back);
        row.add("arrival", link.arrival);
        links.add(std::move(row));
    }
    result.add("links", std::move(links));

    // C# casts the eye to int: toward zero, not rounded.
    JsonItem camera = JsonItem::new_array();
    camera.add(static_cast<int>(camera_.eye.x));
    camera.add(static_cast<int>(camera_.eye.y));
    camera.add(static_cast<int>(camera_.eye.z));
    result.add("camera", std::move(camera));
    result.add("dirty", session_.is_dirty());
    result.add("saveMod", JsonItem::string_value(save_slot_.name()));
    result.add("nextUndo",
               JsonItem::string_value(session_.history().undo_label()));
    result.add("nextRedo",
               JsonItem::string_value(session_.history().redo_label()));
    return result;
}

}  // namespace skynet::editor
