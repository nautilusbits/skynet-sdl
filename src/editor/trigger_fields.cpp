#include "editor/trigger_fields.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <exception>
#include <functional>
#include <utility>

#include "retroeng/core/log.h"
#include "retroeng/core/world_definition.h"
#include "assets/missions/mission_file.h"
#include "editor/editor_session.h"
#include "editor/editor_world.h"
#include "editor/mission_edits.h"
#include "editor/selection.h"
#include "editor/shown_level.h"
#include "editor/transform_tool.h"
#include "editor/trigger_graph.h"
#include "editor/view_click.h"
#include "formats/map_file.h"
#include "world/behaviour/act_rules.h"

namespace skynet::editor {

namespace {

using behaviour::ActRules;

constexpr const char* back_choice = "(back)";
constexpr const char* closed_choice = "(closed)";

std::string lower(std::string text) {
    std::transform(text.begin(), text.end(), text.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return text;
}

}  // namespace

TriggerFields::TriggerFields(EditorSession& session, ShownLevel& shown, Selection& selection,
                             ViewClick& click, TransformTool& transform)
    : session_(session), shown_(shown), selection_(selection), click_(click), transform_(transform) {}

std::optional<TriggerSubject> TriggerFields::subject() const {
    TriggerSubject s;
    if (!session_.doc() || !selection_.entity(s.instance, s.entity) || s.entity == nullptr) {
        return std::nullopt;
    }

    // Without its layer (none known) only the exit shows.
    if (const std::optional<std::string> layer = session_.layer_of(s.instance)) {
        s.layer = *layer;
        s.map = &session_.doc()->map(*layer);
    }
    return s;
}

std::string TriggerFields::label(const TriggerSubject& s) const {
    return EditorWorld::label(*s.map, *s.entity);
}

// ---- the link -----------------------------------------------------------------

namespace {

/// One link edit, its failure logged.
void link_edit(EditorSession& session, const std::function<void()>& body) {
    try {
        session.doc()->end_drag();
        body();
    } catch (const std::exception& failure) {
        retroeng::Log::warn("Edit", std::string("Link: ") + failure.what());
    }
}

}  // namespace

bool TriggerFields::marker(const TriggerSubject& s) const { return s.entity->marker_type >= 0; }

bool TriggerFields::no_link(const TriggerSubject& s) const {
    return s.entity->variant() == formats::MapEntityVariant::Mesh && !s.entity->link;
}

void TriggerFields::add_link(const TriggerSubject& s) {
    const formats::MapEntity& e = *s.entity;
    link_edit(session_, [&] {
        session_.doc()->edit_link(s.layer, e.file_offset, e.act_type, e.link_next);
    });
}

std::string TriggerFields::act_label(int act) { return "Action: " + TriggerChains::act_title(act); }

std::vector<int> TriggerFields::acts(const std::string& filter) {
    const std::string needle = lower(filter);
    std::vector<int> acts;
    for (const int act : TriggerChains::known_acts()) {
        if (needle.empty() || lower(TriggerChains::act_name(act)).find(needle) != std::string::npos) {
            acts.push_back(act);
        }
    }
    return acts;
}

void TriggerFields::set_act(const TriggerSubject& s, int act) {
    if (act == s.entity->act_type) {
        return;
    }
    const int key = s.entity->file_offset;
    link_edit(session_, [&] { session_.doc()->edit_link(s.layer, key, act); });
}

void TriggerFields::set_next(const std::string& layer, int key, int next) {
    if (!session_.doc()) {
        return;
    }
    session_.doc()->end_drag();
    try {
        session_.doc()->edit_link(layer, key, std::nullopt, next);
    } catch (const std::exception& e) {
        retroeng::Log::warn("Edit", std::string("Next link: ") + e.what());
        return;
    }
    retroeng::Log::info("Edit", layer + " @" + std::to_string(key) + ": next " + std::to_string(next));
}

bool TriggerFields::picking(const TriggerSubject& s) const {
    return click_.link_from && click_.link_from->first == s.layer &&
           click_.link_from->second == s.entity->file_offset;
}

void TriggerFields::toggle_pick(const TriggerSubject& s) {
    if (picking(s)) {
        click_.link_from.reset();
        return;
    }
    click_.link_from = std::make_pair(s.layer, s.entity->file_offset);
    click_.armed.reset();
    transform_.cancel();
}

bool TriggerFields::next_lost(const TriggerSubject& s) const {
    return s.entity->link_next > 0 && s.map->try_get_entity_at(s.entity->link_next) == nullptr;
}

bool TriggerFields::destroys(const TriggerSubject& s) const {
    return s.entity->variant() == formats::MapEntityVariant::Mesh && s.entity->link;
}

void TriggerFields::set_destroy_type(const TriggerSubject& s, int value) {
    if (!destroys(s) || value == s.entity->link->destroy_type) {
        return;
    }
    const int key = s.entity->file_offset;
    link_edit(session_, [&] {
        session_.doc()->edit_link(s.layer, key, std::nullopt, std::nullopt, value);
    });
}

void TriggerFields::set_destroy_param(const TriggerSubject& s, int value) {
    if (!destroys(s) || value == s.entity->link->destroy_param) {
        return;
    }
    const int key = s.entity->file_offset;
    link_edit(session_, [&] {
        session_.doc()->edit_link(s.layer, key, std::nullopt, std::nullopt, std::nullopt, value);
    });
}

void TriggerFields::set_state(const TriggerSubject& s, int state) {
    if (state == s.entity->state_byte) {
        return;
    }
    const int key = s.entity->file_offset;
    link_edit(session_, [&] { session_.doc()->set_field(s.layer, key, "state", state); });
}

std::string TriggerFields::state_text(int state) {
    std::string text = (state & 1) != 0 ? "armed" : "off";
    const auto add = [&text](const char* bit) {
        text += ", ";
        text += bit;
    };
    if ((state & 2) != 0) {
        add("shot");
    }
    if ((state & 4) != 0) {
        add("death");
    }
    if ((state & ActRules::wall_button_bit) != 0) {
        add("button");
    }
    if ((state & ActRules::pad_bit) != 0) {
        add("pad");
    }
    return text;
}

// ---- the chain ----------------------------------------------------------------

TriggerChain TriggerFields::chain(const TriggerSubject& s) const {
    TriggerChain c;
    c.records = TriggerChains::chain(*s.map, s.entity->file_offset, c.at);
    c.incoming = static_cast<int>(TriggerChains::incoming(*s.map, s.entity->file_offset).size());
    if (c.records.size() > 1) {
        const formats::MapEntity* tail = s.map->try_get_entity_at(c.records.back());
        c.loop = tail != nullptr && TriggerChains::next_of(*s.map, *tail) >= 0;
    }
    return c;
}

std::string TriggerFields::chain_label(const TriggerSubject& s, int index, int key) const {
    const formats::MapEntity* record = s.map->try_get_entity_at(key);
    if (record == nullptr) {
        return "";
    }
    return (index == 0 ? "   " : "-> ") + TriggerChains::label(*s.map, *record);
}

void TriggerFields::select_record(int key) {
    selection_.select(OutlinerItem{*shown_.instance(), key});
}

// ---- the exit -----------------------------------------------------------------

TriggerExit TriggerFields::exit(const TriggerSubject& s) const {
    TriggerExit x;
    if (!session_.world()) {
        return x;
    }
    x.link = session_.world()->world().link(s.instance, s.entity->file_offset);
    x.exit_act = s.entity->marker_type < 0 && s.entity->act_type == ActRules::exit_act;
    x.editable = session_.doc()->mission_path().has_value();
    return x;
}

std::string TriggerFields::unlinked_text(const TriggerSubject& s) {
    char line[128];
    std::snprintf(line, sizeof line, "Exit not connected (the map file says MAP.%03d, arrival set %d)",
                  s.entity->param16, s.entity->param8);
    return line;
}

void TriggerFields::add_exit(const TriggerSubject& s) {
    // To the instance of the record's own map, else the first.
    const std::vector<retroeng::WorldInstance>& instances = session_.world()->world().instances();
    std::string to = instances.empty() ? std::string() : instances.front().id;
    for (const retroeng::WorldInstance& i : instances) {
        if (missions::MissionFile::layer_map(i) == s.entity->param16) {
            to = i.id;
            break;
        }
    }
    if (to.empty()) {
        return;
    }

    const std::string instance = s.instance;
    const int source = s.entity->file_offset;
    const int arrival = s.entity->param8;
    session_.edit_mission("Add exit", [&](const missions::MissionFile& m) {
        return MissionEdits::set_exit(m, instance, source, to, false, arrival);
    });
}

std::vector<std::string> TriggerFields::exit_choices() const {
    std::vector<std::string> choices{back_choice, closed_choice};
    for (const retroeng::WorldInstance& i : session_.world()->world().instances()) {
        choices.push_back(i.id);
    }
    return choices;
}

std::string TriggerFields::exit_target(const retroeng::WorldLink& link) {
    return link.back ? back_choice : link.to.value_or(closed_choice);
}

void TriggerFields::set_exit_target(const retroeng::WorldLink& link, const std::string& choice) {
    if (choice == exit_target(link)) {
        return;
    }
    const bool back = choice == back_choice;
    const std::optional<std::string> to =
        back || choice == closed_choice ? std::nullopt : std::optional<std::string>(choice);
    const retroeng::WorldLink from = link;
    session_.edit_mission("Exit target", [&](const missions::MissionFile& m) {
        return MissionEdits::set_exit(m, from.from, from.source, to, back, from.arrival);
    });
}

void TriggerFields::set_exit_arrival(const retroeng::WorldLink& link, int arrival) {
    if (arrival == link.arrival) {
        return;
    }
    const retroeng::WorldLink from = link;
    session_.edit_mission("Exit arrival", [&](const missions::MissionFile& m) {
        return MissionEdits::set_exit(m, from.from, from.source, from.to, from.back, arrival);
    });
}

void TriggerFields::remove_exit(const retroeng::WorldLink& link) {
    const retroeng::WorldLink from = link;
    session_.edit_mission("Remove exit", [&](const missions::MissionFile& m) {
        return MissionEdits::remove_exit(m, from.from, from.source);
    });
}

}  // namespace skynet::editor
