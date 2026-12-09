#include "editor/trigger_graph_verify.h"

#include <algorithm>
#include <cctype>
#include <deque>
#include <iomanip>
#include <map>
#include <optional>
#include <set>
#include <sstream>
#include <string_view>

#include "editor/edit_document.h"
#include "editor/trigger_driver.h"
#include "editor/trigger_graph.h"
#include "formats/transfrm_prs.h"
#include "world/behaviour/act_rules.h"

namespace skynet::editor {

namespace {

using formats::MapEntity;
using formats::MapFile;

/// "@0773f": a record key in the verifier's spelling.
std::string at_key(int key) {
    std::ostringstream out;
    out << '@' << std::hex << std::setfill('0') << std::setw(5) << key;
    return out.str();
}

bool contains(const std::vector<int>& values, int value) {
    return std::find(values.begin(), values.end(), value) != values.end();
}

/// The effects that are exactly `prefix` followed by digits, the numbers plus
/// `add` (the graph's obj/hint vocabulary: ^obj(\d+)$, ^hint(\d+)$).
std::vector<int> numbers(const std::vector<std::string>& effects,
                         std::string_view prefix, int add) {
    std::vector<int> found;
    for (const std::string& effect : effects) {
        if (effect.size() <= prefix.size() ||
            effect.compare(0, prefix.size(), prefix) != 0) {
            continue;
        }
        bool digits = true;
        for (std::size_t i = prefix.size(); i < effect.size(); ++i) {
            if (std::isdigit(static_cast<unsigned char>(effect[i])) == 0) {
                digits = false;
                break;
            }
        }
        if (!digits) {
            continue;
        }
        int value = 0;
        for (std::size_t i = prefix.size(); i < effect.size(); ++i) {
            value = value * 10 + (effect[i] - '0');
        }
        found.push_back(value + add);
    }
    return found;
}

/// The records the chain walks from `key`: next to the end, a loop or an
/// actor.
std::vector<int> walk(const MapFile& map, int key) {
    std::vector<int> walked;
    for (int k = key;;) {
        const MapEntity* entity = map.try_get_entity_at(k);
        if (entity == nullptr || contains(walked, k)) {
            break;
        }
        walked.push_back(k);
        if (entity->is_actor()) {
            break;
        }
        k = TriggerChains::next_of(map, *entity);
    }
    return walked;
}

/// True for a record whose firing shows in the effects by its key: a mover
/// that travels, a light.
bool visible(const MapFile& map, int key) {
    const MapEntity* entity = map.try_get_entity_at(key);
    if (entity == nullptr) {
        return false;
    }
    const behaviour::ActRule rule = behaviour::ActRules::rule(
        entity->act_type, static_cast<int>(entity->variant()));
    const std::optional<behaviour::MoverParams> mover =
        behaviour::ActRules::mover(entity->act_type);
    return entity->marker_type < 0 &&
           (rule.kind == behaviour::ActKind::Light ||
            (rule.kind == behaviour::ActKind::Mover && mover &&
             mover->span > 0.0f));
}

/// The records that set the chain off: every record leading into it (any
/// distance) or in it that the player sets off; none: its first records, by
/// the chain alone.
std::vector<int> starts(const MapFile& map, const std::vector<int>& keys) {
    std::set<int> upstream(keys.begin(), keys.end());
    std::deque<int> queue(keys.begin(), keys.end());
    while (!queue.empty()) {
        const int k = queue.front();
        queue.pop_front();
        for (const int from : TriggerChains::incoming(map, k)) {
            if (upstream.insert(from).second) {
                queue.push_back(from);
            }
        }
    }

    std::vector<int> found;
    for (const int k : upstream) {
        const MapEntity* entity = map.try_get_entity_at(k);
        if (entity != nullptr && TriggerFire::mode(*entity) != "chain") {
            found.push_back(k);
        }
    }
    if (!found.empty()) {
        return found;
    }

    for (const int k : upstream) {
        if (TriggerChains::incoming(map, k).empty()) {
            found.push_back(k);
        }
    }
    if (found.empty()) {
        found.push_back(!keys.empty() ? keys.front() : -1);
    }
    return found;
}

bool started(const MapFile& map, const std::vector<int>& keys) {
    for (const int k : starts(map, keys)) {
        const MapEntity* entity = map.try_get_entity_at(k);
        if (entity != nullptr && TriggerFire::mode(*entity) != "chain") {
            return true;
        }
    }
    return false;
}

std::optional<SourceRun> run(const MapFile& map,
                             const formats::TransfrmPrs& transfrm, int key) {
    const std::optional<FireResult> fired = TriggerFire::fire(map, transfrm, key);
    if (!fired) {
        return std::nullopt;
    }

    std::vector<int> reached;
    if (fired->touched.size() > 1) {
        reached.assign(fired->touched.begin() + 1, fired->touched.end());
    }

    std::vector<int> missed;
    for (const int k : walk(map, key)) {
        if (k != key && !contains(fired->touched, k) && visible(map, k)) {
            missed.push_back(k);
        }
    }

    std::vector<std::string> exits;
    for (const std::string& effect : fired->effects) {
        if (effect.rfind("exit", 0) == 0) {
            exits.push_back(effect);
        }
    }

    SourceRun result;
    result.source = key;
    result.mode = fired->mode;
    result.effects = fired->effects;
    result.reached = std::move(reached);
    result.missed = std::move(missed);
    result.objectives = numbers(fired->effects, "obj", 1);
    result.hints = numbers(fired->effects, "hint", 1);
    result.exits = std::move(exits);
    result.fails = std::find(fired->effects.begin(), fired->effects.end(),
                             "fail") != fired->effects.end();
    return result;
}

ChainVerdict verdict(
    const MapFile& map, const formats::TransfrmPrs& transfrm, int head,
    const std::string& what, const std::vector<int>& keys,
    std::map<int, std::optional<SourceRun>>* fired) {
    std::map<int, std::optional<SourceRun>> local;
    std::map<int, std::optional<SourceRun>>& runs = fired ? *fired : local;

    std::vector<SourceRun> lines;
    for (const int start : starts(map, keys)) {
        const auto found = runs.find(start);
        std::optional<SourceRun> result;
        if (found != runs.end()) {
            result = found->second;
        } else {
            result = run(map, transfrm, start);
            runs[start] = result;
        }
        if (result) {
            lines.push_back(*result);
        }
    }

    ChainVerdict chain;
    chain.head = head;
    chain.what = what;
    chain.keys = keys;
    chain.runs = std::move(lines);
    return chain;
}

}  // namespace

std::string SourceRun::summary() const {
    std::vector<std::string> parts;
    for (const int objective : objectives) {
        parts.push_back("objective M" + std::to_string(objective));
    }
    for (const int hint : hints) {
        parts.push_back("hint " + std::to_string(hint));
    }
    parts.insert(parts.end(), exits.begin(), exits.end());
    if (fails) {
        parts.push_back("mission fails");
    }

    std::string what;
    if (parts.empty() && effects.empty()) {
        what = "nothing happens";
    } else if (parts.empty()) {
        what = "no mission effect";
    } else {
        for (std::size_t i = 0; i < parts.size(); ++i) {
            if (i != 0) {
                what += ", ";
            }
            what += parts[i];
        }
    }

    std::string reach = "; reaches " + std::to_string(reached.size());
    if (!missed.empty()) {
        reach += ", misses " + std::to_string(missed.size());
    }
    return mode + " " + at_key(source) + ": " + what + reach;
}

std::vector<std::pair<int, std::string>> ChainVerdict::problems() const {
    std::vector<std::pair<int, std::string>> found;
    for (const SourceRun& r : runs) {
        if (r.effects.empty() && r.reached.empty()) {
            found.emplace_back(r.source, r.mode + ": nothing happens");
        }
        if (r.fails) {
            found.emplace_back(r.source, r.mode + ": the mission fails");
        }
        for (const int k : r.missed) {
            found.emplace_back(k, "not reached from " + at_key(r.source));
        }
    }
    return found;
}

std::vector<ChainVerdict> GraphVerify::edited(
    EditDocument& doc, const std::string& layer,
    const formats::TransfrmPrs& transfrm) {
    const MapFile& map = doc.map(layer);
    const std::vector<ChainChange> diff =
        graph_diff(layer, doc.base_map(layer), map);

    std::vector<ChainVerdict> list;
    for (const ChainChange& change : diff) {
        if (change.what == "removed") {
            ChainVerdict chain;
            chain.head = change.head;
            chain.what = change.what;
            chain.keys = change.keys;
            list.push_back(std::move(chain));
        } else {
            list.push_back(verdict(map, transfrm, change.head, change.what,
                                   change.keys, nullptr));
        }
    }
    return list;
}

std::vector<ChainVerdict> GraphVerify::all(
    EditDocument& doc, const std::string& layer,
    const formats::TransfrmPrs& transfrm) {
    const MapFile& map = doc.map(layer);
    const std::vector<ChainChange> diff =
        graph_diff(layer, doc.base_map(layer), map);

    std::map<int, std::string> edited;
    for (const ChainChange& change : diff) {
        if (change.what == "removed") {
            continue;
        }
        for (const int k : change.keys) {
            edited.emplace(k, change.what);  // TryAdd: the first chain wins.
        }
    }

    // Each node in the first chain that walks it, as graph_diff groups them.
    const std::map<int, const MapEntity*> nodes = TriggerVerifier::nodes(map);
    std::set<int> seen;
    std::map<int, std::optional<SourceRun>> fired;
    std::vector<ChainVerdict> list;
    for (const auto& entry : nodes) {
        const int k = entry.first;
        if (seen.count(k) != 0) {
            continue;
        }

        int at = 0;
        std::vector<int> chain;
        for (const int id : TriggerChains::chain(map, k, at)) {
            if (nodes.count(id) != 0) {
                chain.push_back(id);
            }
        }
        if (!contains(chain, k)) {
            chain.push_back(k);
        }

        seen.insert(chain.begin(), chain.end());
        std::string what;
        bool named = false;
        for (const int id : chain) {
            const auto found = edited.find(id);
            if (found != edited.end()) {
                what = found->second;
                named = true;
                break;
            }
        }
        if (!named) {
            if (!started(map, chain)) {
                // Nothing sets it off: the graph's checks warn of that
                // (unfired, dead loop); firing it says nothing more.
                continue;
            }
            what = "chain";
        }

        const int head = *std::min_element(chain.begin(), chain.end());
        list.push_back(verdict(map, transfrm, head, what, chain, &fired));
    }

    for (const ChainChange& change : diff) {
        if (change.what != "removed") {
            continue;
        }
        ChainVerdict chain;
        chain.head = change.head;
        chain.what = change.what;
        chain.keys = change.keys;
        list.push_back(std::move(chain));
    }
    return list;
}

ChainVerdict GraphVerify::chain(const MapFile& map,
                                const formats::TransfrmPrs& transfrm, int key) {
    int at = 0;
    return verdict(map, transfrm, key, "chain",
                   TriggerChains::chain(map, key, at), nullptr);
}

}  // namespace skynet::editor
