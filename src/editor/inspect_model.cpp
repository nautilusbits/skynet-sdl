#include "editor/inspect_model.h"

#include <algorithm>
#include <cstdio>
#include <exception>
#include <unordered_map>
#include <utility>

#include "retroeng/core/command_registry.h"
#include "retroeng/core/log.h"
#include "editor/editor_prefs.h"
#include "gameplay/campaign/destruction_table.h"
#include "gameplay/campaign/game_session.h"
#include "gameplay/campaign/pickup_table.h"
#include "gameplay/weapons/weapon_system.h"
#include "ui/devtools/game_samples.h"
#include "ui/devtools/objective_pointer.h"

namespace skynet::editor {

namespace {

namespace commands = retroeng::commands;

/// The lines are made again four times a second, the pointer's search once
/// a second (the F12 overlay's rates; session seconds).
constexpr float lines_refresh = 0.25f;
constexpr float pointer_refresh = 1.0f;

const char* on_off(bool on) { return on ? "on" : "off"; }

/// `at` is unset or `clock` passed it by `every` (or went back: a new map's
/// clock).
bool due(float at, float clock, float every) {
    return at < 0.0f || clock < at || clock - at >= every;
}

}  // namespace

InspectModel::InspectModel(EditorPrefs& prefs, std::function<void()> changed)
    : prefs_(prefs), changed_(std::move(changed)) {}

InspectModel::~InspectModel() = default;

bool& InspectModel::flag(InspectPart part) const {
    switch (part) {
        case InspectPart::Info:
            return prefs_.inspect_info;
        case InspectPart::Robots:
            return prefs_.inspect_robots;
        case InspectPart::Dead:
            return prefs_.inspect_dead;
        case InspectPart::Destructibles:
            return prefs_.inspect_destructibles;
        case InspectPart::Triggers:
            return prefs_.inspect_triggers;
        case InspectPart::Window:
            break;
    }
    return prefs_.show_inspect;
}

bool InspectModel::on(InspectPart part) const { return flag(part); }

void InspectModel::set(InspectPart part, Toggle to) {
    bool& value = flag(part);
    const bool wanted = to == Toggle::On;
    if (value == wanted) {
        return;
    }

    value = wanted;
    // A shut window gives the mouse back to the look.
    if (part == InspectPart::Window && !wanted) {
        interactive_ = false;
    }
    if (changed_) {
        changed_();
    }
}

float InspectModel::distance() const { return prefs_.inspect_distance; }

void InspectModel::set_distance(float units) {
    const float wanted = std::clamp(units, EditorPrefs::min_inspect_distance,
                                    EditorPrefs::max_inspect_distance);
    if (prefs_.inspect_distance == wanted) {
        return;
    }

    prefs_.inspect_distance = wanted;
    if (changed_) {
        changed_();
    }
}

std::string InspectModel::status() const {
    char line[200] = {};
    std::snprintf(line, sizeof(line),
                  "inspect: info %s, robots %s, dead %s, destructibles %s, "
                  "triggers %s, distance %.0f, window %s",
                  on_off(on(InspectPart::Info)), on_off(on(InspectPart::Robots)),
                  on_off(on(InspectPart::Dead)),
                  on_off(on(InspectPart::Destructibles)),
                  on_off(on(InspectPart::Triggers)),
                  static_cast<double>(distance()),
                  on_off(on(InspectPart::Window)));
    return line;
}

void InspectModel::register_commands(commands::CommandRegistry& registry) {
    registry.add(
        "inspect",
        "inspect [info|robots|dead|destructibles|triggers|window [on|off] | "
        "distance <units>]",
        [this](const commands::CommandArgs& args) {
            if (args.is_empty()) {
                return status();
            }

            if (commands::equals_ignore_case(args.word(0), "distance")) {
                set_distance(args.float_value(
                    1, EditorPrefs::min_inspect_distance,
                    EditorPrefs::max_inspect_distance));
                return status();
            }

            const InspectPart part = args.choice(
                0, std::unordered_map<std::string, InspectPart>{
                       {"info", InspectPart::Info},
                       {"robots", InspectPart::Robots},
                       {"dead", InspectPart::Dead},
                       {"destructibles", InspectPart::Destructibles},
                       {"triggers", InspectPart::Triggers},
                       {"window", InspectPart::Window}});
            set(part, args.switch_value(1, on(part)) ? Toggle::On
                                                       : Toggle::Off);
            return status();
        },
        "the preview's Inspect overlay: the F12 lines, labels at robots, "
        "destructibles and triggers");
}

void InspectModel::start() {
    pointer_ = std::make_unique<devtools::ObjectivePointer>();
    objectives_ = devtools::ObjectiveReport::none();
    lines_at_ = -1.0f;
    pointer_at_ = -1.0f;
    interactive_ = false;
    info_.clear();
    labels_.clear();
    records_ = RecordIndex{};
    records_of_ = LevelEntry{};
}

void InspectModel::collect(campaign::GameSession& session) {
    labels_.clear();
    if (on(InspectPart::Info)) {
        collect_info(session);
    } else {
        info_.clear();
    }

    if (on(InspectPart::Robots)) {
        collect_robots(session);
    }
    if (on(InspectPart::Destructibles) || on(InspectPart::Triggers)) {
        collect_records(session);
    }
}

bool InspectModel::keeps(const RobotFacts& facts) const {
    if (!on(InspectPart::Robots)) {
        return false;
    }
    if (facts.life == RobotLife::Dead && !on(InspectPart::Dead)) {
        return false;
    }
    return facts.distance <= distance();
}

bool InspectModel::keeps(InspectPart part, float units) const {
    return on(part) && units <= distance();
}

void InspectModel::collect_info(campaign::GameSession& session) {
    if (!pointer_) {
        start();
    }

    const float clock = session.clock();
    if (due(pointer_at_, clock, pointer_refresh)) {
        pointer_at_ = clock;
        objectives_ = pointer_->find(session);
    }
    if (due(lines_at_, clock, lines_refresh) || info_.empty()) {
        lines_at_ = clock;
        info_ = devtools::GameLines::lines(
            devtools::GameSamples::player(session),
            devtools::GameSamples::robots(session), objectives_);
    }

    // The pointer's target as a label (the F12 overlay's box in the view).
    if (!objectives_.target) {
        return;
    }
    InspectLabel label;
    label.kind = LabelKind::Objective;
    label.at = objectives_.target->position;
    label.distance = (session.player().position - label.at).length();
    label.lines = {objectives_.target->text};
    labels_.push_back(std::move(label));
}

void InspectModel::collect_robots(campaign::GameSession& session) {
    const enemies::Robots* fleet = session.robots();
    if (fleet == nullptr) {
        return;
    }

    RobotScene scene;
    scene.ai = session.robot_ai();
    scene.weapons = &session.weapons().table();
    scene.damage_scale = session.weapons().damage_to_player;
    scene.feet = session.player().position;
    for (const std::unique_ptr<enemies::Enemy>& robot : fleet->all()) {
        const RobotFacts facts = InspectLabels::facts(*robot, scene);
        if (!keeps(facts)) {
            continue;
        }

        InspectLabel label;
        label.kind = LabelKind::Robot;
        label.tone = facts.life == RobotLife::Dead ? LabelTone::Dead
                                                   : LabelTone::Live;
        label.at = robot->centre();
        label.distance = facts.distance;
        label.lines = InspectLabels::robot_lines(
            facts, InspectLabels::detail_at(facts.distance));
        labels_.push_back(std::move(label));
    }
}

void InspectModel::collect_records(campaign::GameSession& session) {
    const formats::MapFile* map = session.map_file();
    const behaviour::LevelBehaviour* level = session.behaviour();
    if (map == nullptr || level == nullptr) {
        return;
    }

    // The records are found once per map entry; only their state is read
    // per frame. A table that does not read leaves no labels, not a crash.
    const LevelEntry entry{session.map_number(), session.maps_entered()};
    if (records_of_ != entry) {
        records_ = RecordIndex{};
        records_of_ = entry;
        try {
            if (!destruction_) {
                destruction_ = std::make_unique<campaign::DestructionTable>(
                    campaign::DestructionTable::load());
            }
            records_ = InspectLabels::index(*map, *level, *destruction_,
                                            *campaign::PickupTable::items());
        } catch (const std::exception& error) {
            retroeng::Log::warn("Inspect", std::string("No record labels: ") +
                                               error.what());
        }
    }

    const retroeng::Vec3 feet = session.player().position;
    for (const RecordIndex::Destructible& entry : records_.destructibles) {
        if (!keeps(InspectPart::Destructibles, (entry.at - feet).length())) {
            continue;
        }
        const DestructibleFacts facts =
            InspectLabels::facts(entry, *level, feet);
        InspectLabel label;
        label.kind = LabelKind::Destructible;
        label.tone = facts.life == RecordLife::Spent ? LabelTone::Spent
                                                     : LabelTone::Live;
        label.at = entry.at;
        label.distance = facts.distance;
        label.lines = InspectLabels::destructible_lines(
            facts, InspectLabels::detail_at(facts.distance));
        labels_.push_back(std::move(label));
    }

    for (const RecordIndex::Trigger& entry : records_.triggers) {
        if (!keeps(InspectPart::Triggers, (entry.at - feet).length())) {
            continue;
        }
        const TriggerFacts facts = InspectLabels::facts(entry, *level, feet);
        InspectLabel label;
        label.kind = LabelKind::Trigger;
        label.tone = facts.life == RecordLife::Spent ? LabelTone::Spent
                                                     : LabelTone::Live;
        label.at = entry.at;
        label.distance = facts.distance;
        label.lines = InspectLabels::trigger_lines(
            facts, InspectLabels::detail_at(facts.distance));
        label.links = entry.path;
        labels_.push_back(std::move(label));
    }
}

}  // namespace skynet::editor
