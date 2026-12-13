// Port of SkyNet.Game/DevTools/ObjectivePointer.cs.

#include "ui/devtools/objective_pointer.h"

#include <algorithm>
#include <deque>
#include <iomanip>
#include <limits>
#include <locale>
#include <set>
#include <sstream>
#include <utility>

#include "world/behaviour/act_rules.h"
#include "world/behaviour/behaviour_model.h"
#include "gameplay/campaign/game_session.h"

namespace skynet::devtools {

namespace {

/// A record reached only through itself is a guess: it loses to a real head.
constexpr float unsure_penalty = 1e7f;
constexpr int max_chain_depth = 8;
constexpr int death_act_bit = 4;
constexpr int act_spent = 0xFE;
constexpr int robot_marker = 2;
/// Maps one search may open, and how many doorways deep it goes.
constexpr int max_maps = 16;
constexpr int max_exit_depth = 6;

using retroeng::devtools::OverlayTarget;
using skynet::formats::MapEntity;
using skynet::formats::MapEntityVariant;
using skynet::formats::MapFile;
using skynet::behaviour::ActRules;
using skynet::behaviour::BehaviourModel;
using skynet::behaviour::LevelBehaviour;
using skynet::behaviour::NodeKind;

bool contains(const std::vector<int>& values, int value) {
    return std::find(values.begin(), values.end(), value) != values.end();
}

std::string number(int value) { return std::to_string(value); }

std::string padded_number(int value) {
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << std::setw(3) << std::setfill('0') << value;
    return out.str();
}

std::string hex5(int value) {
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << std::hex << std::nouppercase << std::setw(5) << std::setfill('0')
        << value;
    return out.str();
}

std::string hex2(int value) {
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << std::hex << std::uppercase << std::setw(2) << std::setfill('0')
        << (value & 0xFF);
    return out.str();
}

std::string kind_name(NodeKind kind) {
    switch (kind) {
        case NodeKind::None:
            return "none";
        case NodeKind::Mover:
            return "mover";
        case NodeKind::Destructible:
            return "destructible";
        case NodeKind::Damageable:
            return "damageable";
        case NodeKind::Trigger:
            return "trigger";
        case NodeKind::Exit:
            return "exit";
        case NodeKind::SoundLoop:
            return "soundloop";
        case NodeKind::Voice:
            return "voice";
        case NodeKind::SoundCue:
            return "soundcue";
        case NodeKind::Message:
            return "message";
        case NodeKind::Objective:
            return "objective";
        case NodeKind::Raw:
            return "raw";
    }
    return "none";
}

/// Each record's predecessors: the records whose link points at it.
std::map<int, std::vector<int>> predecessors_of(const MapFile& map) {
    std::map<int, std::vector<int>> into;
    for (const MapEntity& e : map.entities()) {
        if (const MapEntity* next = BehaviourModel::link_of(map, e)) {
            into[next->file_offset].push_back(e.file_offset);
        }
    }
    return into;
}

/// The live records up the chain from `target` that start it: triggers,
/// breakables, and the chain's first records.
std::vector<const MapEntity*> heads(
    const MapFile& map, const LevelBehaviour& behaviour,
    const std::map<int, std::vector<int>>& into, int target) {
    std::vector<const MapEntity*> out;
    std::set<int> seen{target};
    std::vector<int> frontier{target};
    for (int depth = 0; depth < max_chain_depth && !frontier.empty(); ++depth) {
        std::vector<int> next;
        for (const int off : frontier) {
            const auto found = into.find(off);
            if (found == into.end()) {
                continue;
            }

            for (const int from : found->second) {
                if (seen.count(from) != 0) {
                    continue;
                }
                seen.insert(from);
                if (behaviour.act(from) >= act_spent) {
                    continue;
                }
                const MapEntity* e = map.try_get_entity_at(from);
                if (e == nullptr) {
                    continue;
                }

                const NodeKind kind = behaviour.kind_of(from);
                if (kind == NodeKind::Trigger ||
                    kind == NodeKind::Destructible ||
                    into.count(from) == 0) {
                    out.push_back(e);
                }
                next.push_back(from);
            }
        }
        frontier = std::move(next);
    }
    return out;
}

}  // namespace

std::vector<int> ObjectivePointer::all_sections() {
    std::vector<int> all(formats::Briefing::mission_sections);
    for (int i = 0; i < formats::Briefing::mission_sections; ++i) {
        all[static_cast<std::size_t>(i)] = i;
    }
    return all;
}

std::vector<int> ObjectivePointer::pending_sections(
    const campaign::GameSession& session) {
    const behaviour::MissionProgress& p = session.progress();
    if (p.left() <= 0) {
        return {};
    }

    const formats::Briefing* briefing = session.briefing();
    if (briefing == nullptr) {
        return all_sections();
    }

    const behaviour::ProgressSnapshot snapshot = p.snapshot();
    const auto& texts = briefing->mission_texts();
    const int count = std::min<int>(formats::Briefing::mission_sections,
                                   static_cast<int>(snapshot.cursor.size()));
    std::vector<int> pending;
    for (int i = 0; i < count; ++i) {
        if (snapshot.cursor[static_cast<std::size_t>(i)] <
            static_cast<int>(texts[static_cast<std::size_t>(i)].size())) {
            pending.push_back(i);
        }
    }
    return pending;
}

ObjectiveReport ObjectivePointer::find(campaign::GameSession& session) {
    if (&session != session_) {
        session_ = &session;
        maps_.clear();
    }

    if (!session.mission()) {
        return ObjectiveReport::none();
    }

    const missions::Mission mission = *session.mission();
    const behaviour::MissionProgress& progress = session.progress();
    const std::vector<int> pending = pending_sections(session);
    std::vector<std::string> lines;
    lines.reserve(pending.size());
    for (const int index : pending) {
        lines.push_back("[M" + number(index + 1) + "] " +
                        entry(session, index));
    }

    ObjectiveReport report;
    report.mission = mission.number;
    report.total = progress.total();
    report.left = progress.left();
    report.complete = progress.complete();
    report.failed = progress.failed();
    report.pending = lines;
    if (progress.left() <= 0 || pending.empty() ||
        session.behaviour() == nullptr || session.map_file() == nullptr) {
        return report;
    }

    const MapFile& map = *session.map_file();
    LevelBehaviour& behaviour = *session.behaviour();
    const retroeng::Vec3 feet = session.player().position;
    // Any objective act takes one off DOS's counter, its section pending or
    // not (Future Shock mission 10: [M1] is the entry, MAP.100's record is
    // act 0x27).
    const std::vector<int> counted = all_sections();

    std::vector<Source> sources;
    std::map<int, int> robot_counts;
    if (session.robots() != nullptr) {
        for (const std::unique_ptr<enemies::Enemy>& robot :
             session.robots()->all()) {
            const int index = robot->death_act() - ActRules::objective_first;
            if (robot->alive() && contains(counted, index) &&
                (robot->death_state() & death_act_bit) != 0) {
                ++robot_counts[index];
                sources.push_back(Source{
                    robot->position(),
                    "[M" + number(index + 1) + "] <- destroy " + robot->name() +
                        " @" + hex5(robot->marker_offset()),
                    false});
            }
        }
    }

    std::string note;
    if (!robot_counts.empty()) {
        std::vector<std::string> parts;
        parts.reserve(robot_counts.size());
        for (const auto& entry_pair : robot_counts) {
            parts.push_back("[M" + number(entry_pair.first + 1) + "] " +
                            number(entry_pair.second));
        }
        note = "robots whose destruction counts: ";
        for (std::size_t i = 0; i < parts.size(); ++i) {
            if (i > 0) {
                note += ", ";
            }
            note += parts[i];
        }
    }

    records(map, behaviour, counted, sources);
    if (const std::optional<OverlayTarget> here = nearest(sources, feet)) {
        report.target = here;
        report.note = note;
        return report;
    }

    std::string sections;
    for (const int index : pending) {
        if (!sections.empty()) {
            sections += ' ';
        }
        sections += "[M" + number(index + 1) + "]";
    }

    Elsewhere found = elsewhere(session, map, behaviour, counted, feet);
    report.target = found.target;
    const std::string missing =
        "no live source of " + sections + " on MAP." + padded_number(
            session.map_number()) + " or the maps its doorways reach";
    report.note = join_note(note, found.note.value_or(missing));
    return report;
}

std::string ObjectivePointer::describe(const MapFile& map,
                                       const LevelBehaviour& behaviour,
                                       const MapEntity& e) {
    std::string who;
    if (e.variant() == MapEntityVariant::Mesh && e.name_index >= 0 &&
        e.name_index < static_cast<int>(map.names().size())) {
        who = map.names()[static_cast<std::size_t>(e.name_index)];
    } else if (e.is_marker()) {
        who = e.enemy_type >= 0
                  ? "marker " + number(e.marker_type) + " enemy " +
                        number(e.enemy_type)
                  : "marker " + number(e.marker_type);
    } else if (e.sprite_index >= 0) {
        who = sprite_label(e);
    } else {
        who = "record";
    }

    return who + " @" + hex5(e.file_offset) + " act " +
           hex2(behaviour.act(e.file_offset)) + " " +
           kind_name(behaviour.kind_of(e.file_offset));
}

std::string ObjectivePointer::sprite_label(const MapEntity& e) {
    return "sprite " + number(e.sprite_bank()) + "/" +
           number(e.sprite_record());
}

std::optional<OverlayTarget> ObjectivePointer::nearest(
    const std::vector<Source>& sources, const retroeng::Vec3& feet) {
    std::optional<OverlayTarget> best;
    float best_score = std::numeric_limits<float>::infinity();
    for (const Source& source : sources) {
        const float distance = retroeng::distance(feet, source.at);
        const float score = distance + (source.unsure ? unsure_penalty : 0.0f);
        if (score < best_score) {
            best = OverlayTarget{source.at, source.text, distance};
            best_score = score;
        }
    }
    return best;
}

void ObjectivePointer::records(const MapFile& map,
                               const LevelBehaviour& behaviour,
                               const std::vector<int>& pending,
                               std::vector<Source>& into) {
    const std::map<int, std::vector<int>> predecessors =
        predecessors_of(map);
    for (const MapEntity& e : map.entities()) {
        const int off = e.file_offset;
        const int act = behaviour.act(off);
        const int index = act - ActRules::objective_first;
        if (behaviour.kind_of(off) != NodeKind::Objective ||
            !contains(pending, index)) {
            continue;
        }

        const std::string label =
            "[M" + number(index + 1) + "] @" + hex5(off) + " act " + hex2(act);
        const std::vector<const MapEntity*> heads_found =
            heads(map, behaviour, predecessors, off);
        for (const MapEntity* head : heads_found) {
            into.push_back(Source{BehaviourModel::position(*head),
                                  label + " <- " +
                                      describe(map, behaviour, *head),
                                  false});
        }

        if (heads_found.empty()) {
            into.push_back(Source{
                BehaviourModel::position(e),
                label + " (no trigger found: the record itself)", true});
        }
    }
}

void ObjectivePointer::robots(const MapFile& map,
                              const std::vector<int>& pending,
                              std::vector<Source>& into) {
    for (const MapEntity& e : map.entities()) {
        const int index = e.param8 - ActRules::objective_first;
        if (e.variant() == MapEntityVariant::Sprite &&
            e.marker_type == robot_marker && e.enemy_type >= 0 &&
            (e.state_byte & death_act_bit) != 0 && contains(pending, index)) {
            into.push_back(Source{
                BehaviourModel::position(e),
                "[M" + number(index + 1) + "] <- destroy enemy " +
                    number(e.enemy_type) + " @" + hex5(e.file_offset),
                false});
        }
    }
}

ObjectivePointer::Elsewhere ObjectivePointer::elsewhere(
    campaign::GameSession& session, const MapFile& map,
    const LevelBehaviour& behaviour, const std::vector<int>& pending,
    const retroeng::Vec3& feet) {
    const int decade = session.map_number() / 10;
    std::map<int, const MapEntity*> first_exit;
    first_exit[session.map_number()] = nullptr;
    std::deque<std::pair<int, int>> queue;
    queue.emplace_back(session.map_number(), 0);
    int opened = 0;

    while (!queue.empty() && opened < max_maps) {
        const int at_map = queue.front().first;
        const int at_depth = queue.front().second;
        queue.pop_front();

        const MapFile* file = nullptr;
        const LevelBehaviour* rules = nullptr;
        if (at_map == session.map_number()) {
            file = &map;
            rules = &behaviour;
        } else if (const auto current = open(session, at_map)) {
            file = current->first;
            rules = current->second;
        }

        if (file == nullptr || rules == nullptr) {
            continue;
        }

        ++opened;
        if (at_map != session.map_number()) {
            std::vector<Source> found;
            robots(*file, pending, found);
            records(*file, *rules, pending, found);
            if (!found.empty()) {
                const std::string next =
                    "next objective on MAP." + padded_number(at_map) + ": " +
                    found.front().text;
                const auto first = first_exit.find(at_map);
                if (first == first_exit.end() || first->second == nullptr) {
                    return Elsewhere{std::nullopt, next};
                }

                const MapEntity& door = *first->second;
                const retroeng::Vec3 position = BehaviourModel::position(door);
                const std::string to =
                    door.param16 == 0
                        ? std::string("back")
                        : "MAP." + padded_number(door.param16);
                const std::string text =
                    "exit @" + hex5(door.file_offset) + " -> " + to +
                    " (towards MAP." + padded_number(at_map) + ")";
                return Elsewhere{
                    OverlayTarget{position, text,
                                    retroeng::distance(feet, position)},
                    next};
            }
        }

        if (at_depth >= max_exit_depth) {
            continue;
        }

        for (const int off : rules->exits()) {
            const MapEntity* exit = file->try_get_entity_at(off);
            if (exit == nullptr ||
                (at_map == session.map_number() &&
                 rules->act(off) >= act_spent)) {
                continue;
            }

            const int to = exit->param16 == 0 && at_map == session.map_number()
                               ? session.previous_map()
                               : exit->param16;
            if (to <= 0 || to / 10 != decade || first_exit.count(to) != 0) {
                continue;
            }

            first_exit[to] = at_map == session.map_number()
                                 ? exit
                                 : first_exit[at_map];
            queue.emplace_back(to, at_depth + 1);
        }
    }

    return Elsewhere{};
}

std::optional<std::pair<const MapFile*, const LevelBehaviour*>>
ObjectivePointer::open(campaign::GameSession& session, int number) {
    auto found = maps_.find(number);
    if (found == maps_.end()) {
        auto opened = std::make_unique<Opened>();
        if (std::optional<MapFile> map = session.data().load_map(number)) {
            opened->map = std::make_unique<MapFile>(std::move(*map));
            opened->mission =
                std::make_unique<behaviour::MissionProgress>(0);
            opened->behaviour = LevelBehaviour::create(
                session.data(), *opened->map, *opened->mission);
        }
        // A map that does not load stays a placeholder: the answer is cached.
        found = maps_.emplace(number, std::move(opened)).first;
    }

    Opened& opened = *found->second;
    if (!opened.map || !opened.behaviour) {
        return std::nullopt;
    }
    return std::make_pair(opened.map.get(), opened.behaviour.get());
}

std::string ObjectivePointer::entry(const campaign::GameSession& session,
                                    int section) {
    const formats::Briefing* briefing = session.briefing();
    if (briefing == nullptr ||
        section >= formats::Briefing::mission_sections) {
        return {};
    }

    const auto& texts = briefing->mission_texts();
    const auto& cursor =
        session.progress().snapshot().cursor;
    std::string text;
    if (section >= 0 && section < static_cast<int>(cursor.size()) &&
        cursor[static_cast<std::size_t>(section)] <
            static_cast<int>(texts[static_cast<std::size_t>(section)].size())) {
        text = texts[static_cast<std::size_t>(section)]
                     [static_cast<std::size_t>(
                         cursor[static_cast<std::size_t>(section)])];
    }

    std::string joined;
    std::string word;
    for (const char c : text) {
        if (c == ' ' || c == '\r' || c == '\n') {
            if (!word.empty()) {
                if (!joined.empty()) {
                    joined += ' ';
                }
                joined += word;
                word.clear();
            }
        } else {
            word += c;
        }
    }
    if (!word.empty()) {
        if (!joined.empty()) {
            joined += ' ';
        }
        joined += word;
    }

    if (static_cast<int>(joined.size()) > text_width) {
        return joined.substr(0, static_cast<std::size_t>(text_width - 3)) +
               "...";
    }
    return joined;
}

std::string ObjectivePointer::join_note(const std::string& a,
                                        const std::string& b) {
    return a.empty() ? b : a + "; " + b;
}

}  // namespace skynet::devtools
