// The trigger graph's checks: the verifier's view of a map, dead loops, what an
// edit changes of the chains, the issues.

#include <algorithm>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "editor/edit_document.h"
#include "editor/trigger_graph.h"
#include "editor/trigger_text.h"

namespace skynet::editor {

namespace {

using behaviour::ActKind;
using behaviour::ActRules;
using formats::MapEntity;
using formats::MapFile;
using trigger_text::hex2;
using trigger_text::number;

const char* act_kind_name(ActKind kind) {
    switch (kind) {
        case ActKind::None:
            return "none";
        case ActKind::Light:
            return "light";
        case ActKind::Destructible:
            return "destructible";
        case ActKind::Demolish:
            return "demolish";
        case ActKind::Hint:
            return "hint";
        case ActKind::Objective:
            return "objective";
        case ActKind::Fail:
            return "fail";
        case ActKind::Relay:
            return "relay";
        case ActKind::Mover:
            return "mover";
        case ActKind::Water:
            return "water";
        case ActKind::SoundCue:
            return "sound_cue";
        case ActKind::SoundLoop:
            return "sound_loop";
        case ActKind::Voice:
            return "voice";
        case ActKind::ProxGate:
            return "prox_gate";
        case ActKind::Exit:
            return "exit";
        case ActKind::ProxChain:
            return "prox_chain";
        case ActKind::Spawn:
            return "spawn";
        case ActKind::Pickup:
            return "pickup";
        case ActKind::Inert:
            return "inert";
        case ActKind::Undecoded:
            return "undecoded";
    }
    return "none";
}

}  // namespace

std::map<int, const MapEntity*> TriggerVerifier::nodes(const MapFile& map) {
    const std::set<int> into = incoming(map);
    std::map<int, const MapEntity*> list;
    for (const MapEntity& e : map.entities()) {
        const bool wants =
            e.marker_type >= 0
                ? (e.link_next > 0 || into.count(e.file_offset) != 0)
                : (e.act_type > 0 || e.link_next > 0 ||
                   into.count(e.file_offset) != 0 || e.hit_points > 0 ||
                   (e.state_byte & 6) != 0);
        if (wants) {
            list[e.file_offset] = &e;
        }
    }
    return list;
}

std::set<int> TriggerVerifier::incoming(const MapFile& map) {
    std::set<int> set;
    for (const MapEntity& e : map.entities()) {
        if (e.link_next > 0 && map.try_get_entity_at(e.link_next) != nullptr) {
            set.insert(e.link_next);
        }
    }
    return set;
}

std::string TriggerVerifier::kind_name(const MapEntity& entity) {
    if (entity.marker_type >= 0) {
        return "marker";
    }
    return act_kind_name(
        ActRules::rule(entity.act_type, static_cast<int>(entity.variant()))
            .kind);
}

std::vector<std::string> TriggerVerifier::modes(const MapEntity& entity,
                                                const std::string& kind,
                                                bool has_incoming) {
    std::vector<std::string> modes;
    const bool wall_button =
        entity.variant() == formats::MapEntityVariant::Mesh &&
        (entity.state_byte & ActRules::wall_button_bit) != 0 &&
        entity.name_index >= 0;
    if (kind == "prox_gate" &&
        ((entity.state_byte & 6) == 0 || (entity.state_byte & 6) == 6)) {
        modes.push_back("use");
    } else if (kind == "prox_chain") {
        modes.push_back(wall_button ? "use" : "prox");
    } else if (kind == "exit") {
        modes.push_back("touch");
    } else if (kind == "relay") {
        modes.push_back("counter");
    }

    if (entity.variant() == formats::MapEntityVariant::Mesh &&
        (entity.state_byte & ActRules::pad_bit) != 0 &&
        entity.act_type < ActRules::spent_first) {
        modes.push_back("walk");
    }
    if ((entity.state_byte & 2) != 0) {
        modes.push_back("shot");
    }
    const bool dead_pool =
        (entity.state_byte & 6) == 4 &&
        entity.variant() == formats::MapEntityVariant::Mesh &&
        entity.hit_points <= 0;
    if ((entity.state_byte & 4) != 0 && !dead_pool) {
        modes.push_back("death");
    }
    if (has_incoming) {
        modes.push_back("chain");
    }
    return modes;
}

// ---- dead loops and the graph diff ------------------------------------------

std::vector<DeadLoop> dead_loops(const MapFile& map) {
    std::map<int, int> state;  // 1 on the current walk, 2 done
    const std::set<int> into = TriggerVerifier::incoming(map);
    std::vector<DeadLoop> loops;
    for (const MapEntity& start : map.entities()) {
        std::vector<int> path;
        int key = start.file_offset;
        bool closed = false;
        while (state.find(key) == state.end()) {
            state[key] = 1;
            path.push_back(key);
            const MapEntity* e = map.try_get_entity_at(key);
            const int next =
                e != nullptr ? TriggerChains::next_of(map, *e) : -1;
            if (next < 0) {
                break;
            }
            key = next;
            const auto found = state.find(key);
            closed = found != state.end() && found->second == 1;
        }

        if (closed && path.size() > 0) {
            const auto at = std::find(path.begin(), path.end(), key);
            if (at != path.end()) {
                std::vector<int> cycle(at, path.end());
                const std::set<int> members(cycle.begin(), cycle.end());
                bool entered = false;
                for (const MapEntity& other : map.entities()) {
                    if (members.count(other.file_offset) != 0) {
                        continue;
                    }
                    const int n = TriggerChains::next_of(map, other);
                    if (n >= 0 && members.count(n) != 0) {
                        entered = true;
                        break;
                    }
                }
                bool started = false;
                for (const int k : cycle) {
                    const MapEntity* m = map.try_get_entity_at(k);
                    if (m == nullptr) {
                        continue;
                    }
                    for (const std::string& mode : TriggerVerifier::modes(
                             *m, TriggerVerifier::kind_name(*m),
                             into.count(k) != 0)) {
                        if (mode != "chain") {
                            started = true;
                            break;
                        }
                    }
                    if (started) {
                        break;
                    }
                }
                if (!entered && !started) {
                    loops.push_back(
                        DeadLoop{*std::min_element(cycle.begin(), cycle.end()),
                                 static_cast<int>(cycle.size())});
                }
            }
        }

        for (const int k : path) {
            state[k] = 2;
        }
    }
    return loops;
}

namespace {

std::map<int, std::string> graph_signatures(const MapFile& map) {
    const std::set<int> into = TriggerVerifier::incoming(map);
    std::map<int, std::string> graph;
    for (const auto& [key, e] : TriggerVerifier::nodes(map)) {
        const std::string kind = TriggerVerifier::kind_name(*e);
        std::string modes;
        for (const std::string& mode :
             TriggerVerifier::modes(*e, kind, into.count(key) != 0)) {
            if (!modes.empty()) {
                modes += ',';
            }
            modes += mode;
        }
        graph[key] = kind + " " + hex2(e->act_type) + " " +
                     number(TriggerChains::next_of(map, *e)) + " " + modes;
    }
    return graph;
}

std::vector<int> filtered_chain(const std::map<int, std::string>& keep,
                                const MapFile& map, int key) {
    int at = -1;
    std::vector<int> chain = TriggerChains::chain(map, key, at);
    std::vector<int> list;
    for (const int k : chain) {
        if (keep.count(k) != 0) {
            list.push_back(k);
        }
    }
    if (std::find(list.begin(), list.end(), key) == list.end()) {
        list.push_back(key);
    }
    return list;
}

}  // namespace

std::vector<ChainChange> graph_diff(const std::string& layer,
                                    const MapFile& base,
                                    const MapFile& edited) {
    const std::map<int, std::string> before = graph_signatures(base);
    const std::map<int, std::string> after = graph_signatures(edited);
    std::set<int> changed;
    for (const auto& [key, sig] : after) {
        const auto old = before.find(key);
        if (old == before.end() || old->second != sig) {
            changed.insert(key);
        }
    }
    for (const auto& [key, sig] : before) {
        (void)sig;
        if (after.find(key) == after.end()) {
            changed.insert(key);
        }
    }

    std::set<int> seen;
    std::vector<ChainChange> list;
    for (const int key : changed) {
        if (seen.count(key) != 0) {
            continue;
        }
        const bool in_edited = after.count(key) != 0;
        std::vector<int> chain = filtered_chain(in_edited ? after : before,
                                                in_edited ? edited : base, key);
        seen.insert(chain.begin(), chain.end());
        bool all_new = true;
        bool all_gone = true;
        for (const int k : chain) {
            all_new = all_new && before.count(k) == 0;
            all_gone = all_gone && after.count(k) == 0;
        }
        const std::string what = in_edited && all_new     ? "added"
                                 : !in_edited && all_gone ? "removed"
                                                          : "changed";
        list.push_back(ChainChange{
            layer, *std::min_element(chain.begin(), chain.end()), what, chain});
    }
    return list;
}

// ---- the graph's checks -----------------------------------------------------

std::vector<GraphIssue> graph_checks_run(
    const EditDocument& doc, const std::optional<std::string>& instance,
    const MapFile& map, const std::vector<GraphNode>& nodes) {
    std::vector<GraphIssue> issues;
    for (const GraphNode& n : nodes) {
        const MapEntity* e = map.try_get_entity_at(n.id);
        if (e == nullptr) {
            continue;
        }
        auto add = [&](ValidationLevel level, const char* code,
                       std::string text) {
            issues.push_back(GraphIssue{level, code, n.id, std::move(text)});
        };
        if (e->link_next == e->file_offset) {
            add(ValidationLevel::Warning, TriggerGraph::self_link,
                "next leads to the record itself (ignored)");
        } else if (e->link_next > 0 &&
                   map.try_get_entity_at(e->link_next) == nullptr) {
            add(ValidationLevel::Error, TriggerGraph::dangling,
                "next @" + number(e->link_next) + " is no entity of the map");
        }

        if (n.body == NodeBody::Marker) {
            continue;
        }
        if (n.act > 0 && !ActCatalog::is_known(n.act)) {
            add(ValidationLevel::Error, TriggerGraph::unknown_act,
                "act " + hex2(n.act) + " is not in the act table");
        }
        for (const GraphParam& p : n.params) {
            if (!p.read_only() && (p.value < p.min || p.value > p.max)) {
                add(ValidationLevel::Error, TriggerGraph::range_code,
                    p.name + " " + number(p.value) + " is not " +
                        number(p.min) + "-" + number(p.max));
            }
        }
        if (n.info.kind == ActKind::Light && n.body != NodeBody::Light) {
            add(ValidationLevel::Warning, TriggerGraph::light_act,
                "a light act on a record that is no light does nothing");
        }
        // ObjFlipLink stops after an actor: its next is not reached by the
        // walk.
        if (e->is_actor() && n.next >= 0) {
            add(ValidationLevel::Warning, TriggerGraph::actor_cut,
                "the chain walk stops at this actor: its next is not reached");
        }
        if (n.modes.empty() && (e->state_byte & 1) == 0 &&
            n.info.kind != ActKind::None && n.info.kind != ActKind::Inert &&
            n.info.kind != ActKind::Undecoded) {
            add(ValidationLevel::Warning, TriggerGraph::unfired,
                "nothing sets it off: no link in, not armed, no use, shot or "
                "pad");
        }
        if (n.exit && !n.exit->mission_link && n.exit->map > 0 &&
            doc.mission() != nullptr && instance.has_value() &&
            doc.mission()->instance_of(n.exit->map) == nullptr) {
            add(ValidationLevel::Error, TriggerGraph::exit_target,
                "exit to MAP." + number(n.exit->map) +
                    ", which the mission lacks (no exit link)");
        }
    }

    for (const DeadLoop& loop : dead_loops(map)) {
        issues.push_back(GraphIssue{
            ValidationLevel::Warning, TriggerGraph::dead_loop_code, loop.head,
            "a loop of " + number(loop.count) +
                " records that nothing leads into or starts"});
    }
    return issues;
}

}  // namespace skynet::editor
