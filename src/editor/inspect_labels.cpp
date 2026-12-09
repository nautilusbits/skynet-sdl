#include "editor/inspect_labels.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <set>

#include "editor/robot_table_source.h"
#include "editor/trigger_driver.h"
#include "editor/trigger_graph.h"
#include "formats/map_file.h"
#include "gameplay/campaign/destruction_table.h"
#include "gameplay/campaign/pickup_table.h"
#include "gameplay/enemies/enemy.h"
#include "gameplay/enemies/robots.h"
#include "gameplay/weapons/weapon_data.h"
#include "world/behaviour/act_rules.h"
#include "world/behaviour/behaviour_model.h"
#include "world/behaviour/level_behaviour.h"

namespace skynet::editor {

namespace {

using behaviour::ActRules;
using behaviour::BehaviourModel;
using behaviour::LevelBehaviour;
using behaviour::NodeKind;
using enemies::Enemy;
using enemies::EnemyPart;
using enemies::RobotAlert;
using formats::MapEntity;
using formats::MapFile;

/// A chain longer than this is cut (a loop is cut where it closes).
constexpr int chain_limit = 64;
/// The item table's message keys start so ("Str_MEDKIT").
constexpr const char* message_prefix = "Str_";
/// A sprite id is its bank and its record (bank << 7 | record).
constexpr int sprite_bank_shift = 7;
constexpr int sprite_record_mask = 0x7F;

const char* alert_word(RobotAlert alert) {
    switch (alert) {
        case RobotAlert::Idle:
            return "Idle";
        case RobotAlert::Suspicious:
            return "Suspicious";
        case RobotAlert::Investigate:
            return "Investigate";
        case RobotAlert::Combat:
            return "Combat";
        case RobotAlert::Search:
            return "Search";
        case RobotAlert::Return:
            return "Return";
    }
    return "";
}

/// One shot's damage of each firing segment (`part` and its children), each
/// value once: a twin-gun turret says "dmg 25", not "25+25".
void shots(const EnemyPart& part, const RobotScene& scene,
           std::vector<int>& into) {
    if (const formats::AisFire* fire = part.fire()) {
        const std::vector<weapons::AmmoRecord>& ammo = scene.weapons->ammo;
        const int index =
            fire->ammo >= 0 && fire->ammo < static_cast<int>(ammo.size())
                ? fire->ammo
                : enemies::Robots::fallback_ammo;
        if (index < static_cast<int>(ammo.size())) {
            const int points = static_cast<int>(std::lround(
                static_cast<float>(ammo[static_cast<std::size_t>(index)]
                                       .damage) *
                scene.damage_scale));
            if (std::find(into.begin(), into.end(), points) == into.end()) {
                into.push_back(points);
            }
        }
    }

    for (const std::unique_ptr<EnemyPart>& child : part.children) {
        shots(*child, scene, into);
    }
}

/// A pool of hit points, TRANSFRM.PRS stages or a demolish act: what a
/// weapon or a chain breaks. A shootable switch with no pool is a trigger.
bool breakable(const MapEntity& e, NodeKind kind) {
    if (kind == NodeKind::Destructible) {
        return true;
    }
    return kind == NodeKind::Damageable &&
           (e.hit_points > 0 || e.act_type == ActRules::demolish);
}

/// The label of the record `key` leads to ("" none).
std::string label_of(const MapFile& map, int key) {
    const MapEntity* e = map.try_get_entity_at(key);
    return e != nullptr ? TriggerChains::label(map, *e) : std::string();
}

/// The records the chain from `e` starts, in order: its next link, then
/// theirs, to the end or a record already in it.
std::vector<int> chain_from(const MapFile& map, const MapEntity& e) {
    std::vector<int> keys;
    std::set<int> seen{e.file_offset};
    for (const MapEntity* at = &e;
         at != nullptr && static_cast<int>(keys.size()) < chain_limit;) {
        const int next = TriggerChains::next_of(map, *at);
        if (next < 0 || !seen.insert(next).second) {
            break;
        }
        keys.push_back(next);
        at = map.try_get_entity_at(next);
    }
    return keys;
}

std::string item_name(const std::string& key) {
    const std::string prefix = message_prefix;
    return key.compare(0, prefix.size(), prefix) == 0 ? key.substr(prefix.size())
                                                      : key;
}

std::string join(const std::vector<std::string>& words, const char* glue) {
    std::string text;
    for (std::size_t i = 0; i < words.size(); ++i) {
        text += (i > 0 ? glue : "") + words[i];
    }
    return text;
}

}  // namespace

RobotFacts InspectLabels::facts(const Enemy& robot, const RobotScene& scene) {
    RobotFacts f;
    f.name = robot.name();
    f.type = robot.type_index();
    f.state = robot.state();
    f.hp = robot.hp();
    f.max_hp = robot.max_hp();
    if (scene.weapons != nullptr) {
        shots(robot.root(), scene, f.damage);
    }

    f.life = robot.dead()     ? RobotLife::Dead
             : robot.hidden() ? RobotLife::Waiting
                              : RobotLife::Active;
    f.alert = scene.ai == enemies::RobotAi::Improved
                  ? alert_word(robot.alertness())
                  : (robot.alerted() ? "alerted" : "calm");
    f.sees = robot.sees();

    if (const enemies::AisBrain* brain = robot.brain()) {
        f.scripted = true;
        f.pc = brain->pc();
        f.anim = brain->anim_va();
        f.wait = brain->wait_left();
    }
    f.distance = (robot.position() - scene.feet).length();
    return f;
}

LabelDetail InspectLabels::detail_at(float distance) {
    return distance > full_distance ? LabelDetail::Short : LabelDetail::Full;
}

std::vector<std::string> InspectLabels::robot_lines(const RobotFacts& f,
                                                    LabelDetail detail) {
    char line[160] = {};
    std::vector<std::string> lines;

    // Far off: "t800  hp 120/300".
    if (detail == LabelDetail::Short) {
        std::snprintf(line, sizeof(line), "%s  hp %.0f/%.0f", f.name.c_str(),
                      static_cast<double>(f.hp), static_cast<double>(f.max_hp));
        lines.emplace_back(line);
        return lines;
    }

    lines.push_back(f.name + " #" + std::to_string(f.type) + " " +
                    RobotTableSource::state_name(f.state));

    std::string damage = f.damage.empty() ? "-" : "";
    for (std::size_t i = 0; i < f.damage.size(); ++i) {
        damage += (i > 0 ? "+" : "") + std::to_string(f.damage[i]);
    }
    std::snprintf(line, sizeof(line), "hp %.0f/%.0f  dmg %s",
                  static_cast<double>(f.hp), static_cast<double>(f.max_hp),
                  damage.c_str());
    lines.emplace_back(line);

    lines.push_back(std::string(life_word(f.life)) + "  ai " + f.alert +
                    (f.sees ? ", sees" : ""));

    if (f.scripted) {
        std::snprintf(line, sizeof(line), "AIS pc %06X anim %06X wait %.2f",
                      static_cast<unsigned>(f.pc), static_cast<unsigned>(f.anim),
                      static_cast<double>(f.wait));
        lines.emplace_back(line);
    } else {
        lines.emplace_back("AIS none");
    }

    std::snprintf(line, sizeof(line), "%.0f u",
                  static_cast<double>(f.distance));
    lines.emplace_back(line);
    return lines;
}

const char* InspectLabels::life_word(RobotLife life) {
    switch (life) {
        case RobotLife::Active:
            return "active";
        case RobotLife::Waiting:
            return "waiting";
        case RobotLife::Dead:
            return "dead";
    }
    return "";
}

RecordIndex InspectLabels::index(
    const MapFile& map, const LevelBehaviour& level,
    const campaign::DestructionTable& destruction,
    const std::map<int, campaign::PickupItem>& items) {
    RecordIndex index;
    for (const MapEntity& e : map.entities()) {
        if (e.marker_type >= 0) {
            continue;
        }
        const int key = e.file_offset;
        const int next = TriggerChains::next_of(map, e);

        if (breakable(e, level.kind_of(key))) {
            RecordIndex::Destructible d;
            d.key = key;
            d.at = BehaviourModel::position(e);
            d.name = TriggerChains::label(map, e);
            d.pooled = level.has_hp(key);
            d.max_hp = static_cast<float>(std::max(0, e.hit_points));
            d.stages = static_cast<int>(
                level.transfrm().stages_of(map.entity_name(e)).size());
            if (e.link) {
                d.drops = drop_names(e.link->destroy_type, destruction, items);
                d.blast = std::abs(e.link->destroy_param);
            }
            // A hit (state bit 1) or the death (bit 2) flips the record.
            if ((e.state_byte & 6) != 0 && next >= 0) {
                d.sets_off = label_of(map, next);
            }
            index.destructibles.push_back(std::move(d));
        }

        const std::string mode = TriggerFire::mode(e);
        if (mode == "chain" || (next < 0 && mode != "exit")) {
            continue;
        }
        RecordIndex::Trigger t;
        t.key = key;
        t.at = BehaviourModel::position(e);
        t.name = TriggerChains::label(map, e);
        t.mode = mode;
        for (const int k : chain_from(map, e)) {
            if (const MapEntity* target = map.try_get_entity_at(k)) {
                t.path.push_back(BehaviourModel::position(*target));
            }
        }
        if (next >= 0) {
            t.first = label_of(map, next);
        }
        index.triggers.push_back(std::move(t));
    }
    return index;
}

std::vector<std::string> InspectLabels::drop_names(
    int destroy_type, const campaign::DestructionTable& destruction,
    const std::map<int, campaign::PickupItem>& items) {
    std::vector<std::string> names;
    const int list = destruction.drop_list_of(destroy_type);
    const auto& lists = destruction.drops();
    if (list < 0 || list >= static_cast<int>(lists.size())) {
        return names;
    }

    for (const int sprite : lists[static_cast<std::size_t>(list)]) {
        std::string name = "nothing";
        if (sprite > 0) {
            const auto item = items.find(sprite);
            name = item != items.end()
                       ? item_name(item->second.message_key)
                       : "sprite " + std::to_string(sprite >> sprite_bank_shift) +
                             "/" + std::to_string(sprite & sprite_record_mask);
        }
        if (std::find(names.begin(), names.end(), name) == names.end()) {
            names.push_back(std::move(name));
        }
    }
    return names;
}

DestructibleFacts InspectLabels::facts(const RecordIndex::Destructible& entry,
                                       const LevelBehaviour& level,
                                       const retroeng::Vec3& feet) {
    DestructibleFacts f;
    f.name = entry.name;
    f.pooled = entry.pooled;
    f.hp = std::max(0.0f, level.hp(entry.key));
    f.max_hp = entry.max_hp;
    f.stage = level.stage_of(entry.key);
    f.stages = entry.stages;
    f.life = level.spent(entry.key) ? RecordLife::Spent : RecordLife::Live;
    f.drops = entry.drops;
    f.blast = entry.blast;
    f.sets_off = entry.sets_off;
    f.distance = (entry.at - feet).length();
    return f;
}

TriggerFacts InspectLabels::facts(const RecordIndex::Trigger& entry,
                                  const LevelBehaviour& level,
                                  const retroeng::Vec3& feet) {
    TriggerFacts f;
    f.name = entry.name;
    f.mode = entry.mode;
    f.life = TriggerFire::armed(level, entry.key, entry.mode)
                 ? RecordLife::Live
                 : RecordLife::Spent;
    f.starts = static_cast<int>(entry.path.size());
    f.first = entry.first;
    f.distance = (entry.at - feet).length();
    return f;
}

std::vector<std::string> InspectLabels::destructible_lines(
    const DestructibleFacts& f, LabelDetail detail) {
    char line[160] = {};
    std::vector<std::string> lines;
    const char* life = f.life == RecordLife::Spent ? "destroyed" : "intact";

    // Far off: its name and its pool, or whether it still stands.
    if (detail == LabelDetail::Short) {
        if (f.pooled) {
            std::snprintf(line, sizeof(line), "  hp %.0f/%.0f",
                          static_cast<double>(f.hp),
                          static_cast<double>(f.max_hp));
        } else {
            std::snprintf(line, sizeof(line), "  %s", life);
        }
        lines.push_back(f.name + line);
        return lines;
    }

    lines.push_back(f.name);

    std::string state = "hp -";
    if (f.pooled) {
        std::snprintf(line, sizeof(line), "hp %.0f/%.0f",
                      static_cast<double>(f.hp), static_cast<double>(f.max_hp));
        state = line;
    }
    if (f.stages > 0) {
        std::snprintf(line, sizeof(line), "  stage %d/%d", f.stage + 1,
                      f.stages);
        state += line;
    }
    lines.push_back(state);
    lines.emplace_back(life);

    if (!f.drops.empty() || f.blast > 0) {
        std::string after = f.drops.empty() ? "" : "drops " + join(f.drops, "|");
        if (f.blast > 0) {
            after += (after.empty() ? "" : "  ") + std::string("blast ") +
                     std::to_string(f.blast);
        }
        lines.push_back(after);
    }
    if (!f.sets_off.empty()) {
        lines.push_back("sets off " + f.sets_off);
    }

    std::snprintf(line, sizeof(line), "%.0f u",
                  static_cast<double>(f.distance));
    lines.emplace_back(line);
    return lines;
}

std::vector<std::string> InspectLabels::trigger_lines(const TriggerFacts& f,
                                                      LabelDetail detail) {
    char line[160] = {};
    std::vector<std::string> lines;
    const std::string state = f.life == RecordLife::Spent ? "spent" : "armed";

    // Far off: "GATE  @74213  0xEF use gate  armed".
    if (detail == LabelDetail::Short) {
        lines.push_back(f.name + "  " + state);
        return lines;
    }

    lines.push_back(f.name);
    lines.push_back(f.mode + "  " + state);
    lines.push_back(f.starts == 0 ? std::string("starts nothing")
                                  : "starts " + std::to_string(f.starts) +
                                        ": " + f.first);

    std::snprintf(line, sizeof(line), "%.0f u",
                  static_cast<double>(f.distance));
    lines.emplace_back(line);
    return lines;
}

}  // namespace skynet::editor
