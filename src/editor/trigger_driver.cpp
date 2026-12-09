#include "editor/trigger_driver.h"

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <map>
#include <regex>
#include <stdexcept>
#include <string_view>
#include <utility>

#include "editor/trigger_graph.h"
#include "world/behaviour/behaviour_model.h"

namespace skynet::editor {
namespace {

bool is_space(char c) {
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' ||
           c == '\v';
}

std::string trim(const std::string& text) {
    std::size_t begin = 0;
    while (begin < text.size() && is_space(text[begin])) {
        ++begin;
    }
    std::size_t end = text.size();
    while (end > begin && is_space(text[end - 1])) {
        --end;
    }
    return text.substr(begin, end - begin);
}

/// Splits on every `separator`, keeping empty pieces (String.Split without
/// RemoveEmptyEntries).
std::vector<std::string> split_keep(const std::string& text, char separator) {
    std::vector<std::string> pieces;
    std::size_t start = 0;
    while (true) {
        const std::size_t at = text.find(separator, start);
        if (at == std::string::npos) {
            pieces.push_back(text.substr(start));
            break;
        }
        pieces.push_back(text.substr(start, at - start));
        start = at + 1;
    }
    return pieces;
}

std::string hex5(int value) {
    char text[16];
    std::snprintf(text, sizeof(text), "%05x",
                  static_cast<unsigned>(value));
    return text;
}

int hex_digit(char c) {
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'a' && c <= 'f') {
        return c - 'a' + 10;
    }
    if (c >= 'A' && c <= 'F') {
        return c - 'A' + 10;
    }
    return -1;
}

/// int.TryParse over exactly five hex digits (NumberStyles.HexNumber).
bool parse_hex5(std::string_view text, int& value) {
    if (text.size() != std::size_t{5}) {
        return false;
    }
    int parsed = 0;
    for (const char c : text) {
        const int digit = hex_digit(c);
        if (digit < 0) {
            return false;
        }
        parsed = parsed * 16 + digit;
    }
    value = parsed;
    return true;
}

const std::regex& node_line_pattern() {
    static const std::regex pattern(
        R"(^(\d+) ([0-9a-f]{5}) ([0-9A-F]{2}) (\S+) chain\[[^\]]*\] first\[([^\]]*)\] second\[([^\]]*)\])");
    return pattern;
}

const std::regex& death_hp_pattern() {
    static const std::regex pattern(R"(death:hp(-?\d+))");
    return pattern;
}

struct ModeRow {
    const char* lock;
    const char* row;
};

constexpr ModeRow primary_order[] = {
    {"use", "use"},         {"prox", "prox"},
    {"touch", "exit"},      {"shot", "shot_each"},
    {"death", "shot_death"}, {"counter", "counter"},
    {"path", "path"},
};

std::map<std::string, int> effect_counts(
    const std::vector<std::string>& list) {
    std::map<std::string, int> counts;
    for (const std::string& token : list) {
        ++counts[Equiv::canon(token)];
    }
    return counts;
}

std::string join_tokens(const std::vector<std::string>& tokens) {
    std::string text;
    for (const std::string& token : tokens) {
        if (!text.empty()) {
            text += ' ';
        }
        text += token;
    }
    return text;
}

/// A record's "offset act-name" line, offset lower hex.
std::string entity_name(const formats::MapFile& map_file, int off) {
    const formats::MapEntity* entity = map_file.try_get_entity_at(off);
    if (entity == nullptr) {
        return hex5(off);
    }
    return hex5(off) + " " +
           TriggerChains::act_name(entity->marker_type >= 0 ? 0
                                                            : entity->act_type);
}

}  // namespace

// ---------------------------------------------------------------- Driver ----

Driver::Driver(const formats::MapFile& map_file,
               const formats::TransfrmPrs& transfrm,
               behaviour::MissionProgress& progress,
               std::optional<retroeng::Vec3> feet,
               std::optional<retroeng::Vec3> eye)
    : map_(&map_file),
      mission_(&progress),
      log_(std::make_unique<behaviour::EffectLog>()),
      behaviour_(std::make_unique<behaviour::LevelBehaviour>(
          map_file, transfrm, progress, log_.get())) {
    behaviour_->start(feet.value_or(away), eye.value_or(away));
}

Driver Driver::ready(const formats::MapFile& map_file,
                     const formats::TransfrmPrs& transfrm,
                     behaviour::MissionProgress& progress) {
    Driver driver(map_file, transfrm, progress);
    driver.settle(settle_start);
    driver.drain();
    return driver;
}

bool Driver::is_wall_button(const formats::MapEntity& entity) {
    return entity.variant() == formats::MapEntityVariant::Mesh &&
           (entity.state_byte & behaviour::ActRules::wall_button_bit) != 0 &&
           entity.name_index >= 0;
}

std::vector<std::string> Driver::press(const formats::MapEntity& entity,
                                       const retroeng::Vec3& eye) {
    if (is_wall_button(entity)) {
        behaviour::PlayerProbe probe;
        probe.feet = away;
        probe.eye = away;
        probe.use_pressed = true;
        probe.aimed_owner = entity.file_offset;
        tick(probe);
    } else {
        behaviour_->prox_use(entity.file_offset, eye);
    }
    settle();
    return drain();
}

std::vector<std::string> Driver::walk(int off) {
    behaviour::PlayerProbe probe;
    probe.feet = away;
    probe.eye = away;
    probe.floor_owner = off;
    tick(probe);
    settle();
    return drain();
}

std::vector<std::string> Driver::touch(const retroeng::Vec3& feet) {
    behaviour::PlayerProbe probe;
    probe.feet = feet;
    probe.eye = away;
    tick(probe);
    return drain();
}

std::vector<std::string> Driver::take_exit(const retroeng::Vec3& feet) {
    behaviour::PlayerProbe probe;
    probe.feet = feet;
    probe.eye = away;
    probe.use_pressed = true;
    tick(probe);
    settle(1.0f, feet, away);
    return drain();
}

std::vector<std::string> Driver::shoot(int off, float damage) {
    behaviour_->hit(off, damage);
    settle();
    return drain();
}

std::vector<std::string> Driver::count(int off) {
    if (!behaviour_->enabled(off)) {
        behaviour_->flip(off);
        behaviour::PlayerProbe probe;
        probe.feet = away;
        probe.eye = away;
        tick(probe);
        drain();
    }
    mission_->take(0);
    settle();
    return drain();
}

std::vector<std::string> Driver::chain(int off) {
    behaviour_->flip(off);
    settle();
    return drain();
}

retroeng::Vec3 Driver::position_of(int off) const {
    const formats::MapEntity* entity = map_->try_get_entity_at(off);
    return entity != nullptr ? behaviour::BehaviourModel::position(*entity)
                             : away;
}

void Driver::settle(float min, std::optional<retroeng::Vec3> feet,
                    std::optional<retroeng::Vec3> eye) {
    behaviour::PlayerProbe probe;
    probe.feet = feet.value_or(away);
    probe.eye = eye.value_or(away);
    for (float t = 0.0f; t < settle_max; t += dt) {
        behaviour_->tick(dt, probe);
        if (t < min) {
            continue;
        }
        bool running = false;
        for (const int mover : behaviour_->movers()) {
            if (behaviour_->mover_running(mover)) {
                running = true;
                break;
            }
        }
        if (!running) {
            break;
        }
    }
}

std::vector<std::string> Driver::drain() {
    std::vector<std::string> logged = log_->drain();
    std::vector<std::string> effects;
    effects.reserve(logged.size());
    for (std::string& line : logged) {
        if (line.rfind("destroyed@", 0) != 0) {
            effects.push_back(std::move(line));
        }
    }
    return effects;
}

void Driver::tick(const behaviour::PlayerProbe& probe) {
    behaviour_->tick(dt, probe);
}

// ------------------------------------------------------------- LockNode ----

std::string LockNode::primary_of(const std::vector<std::string>& lock_modes) {
    for (const ModeRow& row : primary_order) {
        for (const std::string& mode : lock_modes) {
            if (mode == row.lock) {
                return row.row;
            }
        }
    }
    return {};
}

bool LockNode::has_walk() const {
    return std::find(modes.begin(), modes.end(), "walk") != modes.end();
}

// ----------------------------------------------------------- TriggerLock ----

std::vector<LockNode> TriggerLock::parse(
    const std::vector<std::string>& lines) {
    std::vector<LockNode> nodes;
    for (const std::string& raw : lines) {
        const std::string line = trim(raw);
        std::smatch match;
        if (!std::regex_search(line, match, node_line_pattern())) {
            continue;
        }

        const std::string mode_field = match[4].str();
        std::vector<std::string> modes;
        if (mode_field != "-") {
            for (const std::string& piece : split_keep(mode_field, ',')) {
                modes.push_back(piece.substr(0, piece.find(':')));
            }
        }

        int death_hp = 0;
        std::smatch hp_match;
        if (std::regex_search(mode_field, hp_match, death_hp_pattern())) {
            death_hp = std::stoi(hp_match[1].str());
        }

        LockNode node;
        node.map = std::stoi(match[1].str());
        node.id = std::stoi(match[2].str(), nullptr, 16);
        node.act = std::stoi(match[3].str(), nullptr, 16);
        node.modes = std::move(modes);
        node.death_hp = death_hp;
        node.first = effects(match[5].str());
        node.second = effects(match[6].str());
        nodes.push_back(std::move(node));
    }
    return nodes;
}

std::vector<LockNode> TriggerLock::load(const std::string& path) {
    std::ifstream file(path);
    if (!file) {
        throw std::runtime_error("cannot read " + path);
    }
    std::vector<std::string> lines;
    std::string line;
    while (std::getline(file, line)) {
        lines.push_back(line);
    }
    return parse(lines);
}

std::vector<std::string> TriggerLock::effects(const std::string& list) {
    if (list == "-") {
        return {};
    }
    std::vector<std::string> tokens;
    for (std::string& token : split_keep(list, ' ')) {
        if (!token.empty()) {
            tokens.push_back(std::move(token));
        }
    }
    return tokens;
}

// ---------------------------------------------------------------- Equiv ----

std::string Equiv::canon(const std::string& token) {
    const std::size_t size = token.size();
    if (size >= std::size_t{2} && token[size - 1] == '0' &&
        (token[size - 2] == '-' || token[size - 2] == '+')) {
        return token.substr(0, size - 2) + "0";
    }
    return token;
}

EquivDiff Equiv::compare(const std::vector<std::string>& want,
                         const std::vector<std::string>& got) {
    const std::map<std::string, int> left = effect_counts(want);
    const std::map<std::string, int> right = effect_counts(got);
    EquivDiff diff;
    for (const auto& [token, count] : left) {
        const auto found = right.find(token);
        const int other = found == right.end() ? 0 : found->second;
        for (int i = count - other; i > 0; --i) {
            diff.missing.push_back(token);
        }
    }
    for (const auto& [token, count] : right) {
        const auto found = left.find(token);
        const int other = found == left.end() ? 0 : found->second;
        for (int i = count - other; i > 0; --i) {
            diff.extra.push_back(token);
        }
    }
    std::sort(diff.missing.begin(), diff.missing.end());
    std::sort(diff.extra.begin(), diff.extra.end());
    return diff;
}

std::string Equiv::why(const std::vector<std::string>& want,
                       const std::vector<std::string>& got) {
    const EquivDiff diff = compare(want, got);
    std::string text;
    if (!diff.missing.empty()) {
        text = "missing " + join_tokens(diff.missing);
    }
    if (!diff.extra.empty()) {
        if (!text.empty()) {
            text += "; ";
        }
        text += "extra " + join_tokens(diff.extra);
    }
    return text;
}

std::string Equiv::join(const std::string& a, const std::string& b) {
    if (a.empty()) {
        return b;
    }
    if (b.empty()) {
        return a;
    }
    return a + "; " + b;
}

// ------------------------------------------------------------ TriggerFire ----

std::optional<FireResult> TriggerFire::fire(
    const formats::MapFile& map_file, const formats::TransfrmPrs& transfrm,
    int key) {
    const formats::MapEntity* entity = map_file.try_get_entity_at(key);
    if (entity == nullptr) {
        return std::nullopt;
    }

    const std::string fire_mode = mode(*entity);
    behaviour::MissionProgress mission(
        fire_mode == "counter" ? behaviour::ActRules::relay_at + 1 : 5);
    Driver driver = Driver::ready(map_file, transfrm, mission);
    const retroeng::Vec3 at = driver.position_of(key);

    std::vector<std::string> effects;
    if (fire_mode == "walk") {
        effects = driver.walk(key);
    } else if (fire_mode == "use" || fire_mode == "prox") {
        effects = driver.press(*entity, at);
    } else if (fire_mode == "exit") {
        effects = driver.touch(at);
        const std::vector<std::string> taken = driver.take_exit(at);
        effects.insert(effects.end(), taken.begin(), taken.end());
    } else if (fire_mode == "shot_each") {
        effects = driver.shoot(key, 1.0f);
    } else if (fire_mode == "shot_death") {
        effects =
            driver.shoot(key, std::max(1.0f, driver.behaviour().hp(key)));
    } else if (fire_mode == "counter") {
        effects = driver.count(key);
    } else {
        effects = driver.chain(key);
    }

    FireResult result;
    result.key = key;
    result.mode = fire_mode;
    result.effects = std::move(effects);
    result.touched.push_back(key);
    for (const std::string& effect : result.effects) {
        const std::size_t at_sign = effect.find('@');
        if (at_sign == std::string::npos ||
            at_sign + std::size_t{6} > effect.size()) {
            continue;
        }
        int off = 0;
        if (!parse_hex5(
                std::string_view(effect).substr(at_sign + 1, std::size_t{5}),
                off)) {
            continue;
        }
        if (std::find(result.touched.begin(), result.touched.end(), off) ==
            result.touched.end()) {
            result.touched.push_back(off);
        }
    }
    return result;
}

std::vector<std::string> TriggerFire::describe(
    const formats::MapFile& map_file, const FireResult& result) {
    std::string line = "Fire " + entity_name(map_file, result.key) + " by " +
                       result.mode + ": ";
    if (result.effects.empty()) {
        line += "nothing happened";
    } else {
        line += join_tokens(result.effects);
    }

    std::vector<std::string> lines;
    lines.push_back(std::move(line));
    for (std::size_t i = 1; i < result.touched.size(); ++i) {
        lines.push_back("  touched " + entity_name(map_file, result.touched[i]));
    }
    return lines;
}

LiveFire TriggerFire::set_off(behaviour::LevelBehaviour& level, int key) {
    const formats::MapEntity* entity = level.map().try_get_entity_at(key);
    if (entity == nullptr) {
        return LiveFire::Refused;
    }

    // The calls Driver's probes reach through the tick, made directly: the
    // running game's own ticks then play what follows.
    const std::string fire_mode = mode(*entity);
    const retroeng::Vec3 at = behaviour::BehaviourModel::position(*entity);
    if (fire_mode == "walk") {
        level.walk_on(key);
    } else if (fire_mode == "use" || fire_mode == "prox") {
        // A wall button by the crosshair, anything else with the eye on it.
        level.prox_use(key, at, Driver::is_wall_button(*entity));
    } else if (fire_mode == "exit") {
        return LiveFire::Doorway;
    } else if (fire_mode == "shot_each") {
        level.hit(key, 1.0f);
    } else if (fire_mode == "shot_death") {
        level.hit(key, std::max(1.0f, level.hp(key)));
    } else if (fire_mode == "counter") {
        return count_down(level, key);
    } else {
        level.flip(key);
    }
    return LiveFire::Done;
}

LiveFire TriggerFire::count_down(behaviour::LevelBehaviour& level, int key) {
    // The relay fires when the counter stands at its word (relay_tick): the
    // objectives above it are taken as a player would finish them.
    behaviour::MissionProgress& mission = level.mission();
    if (mission.left() < behaviour::ActRules::relay_at) {
        return LiveFire::Refused;
    }

    if (!level.enabled(key)) {
        level.flip(key);
    }
    while (mission.left() > behaviour::ActRules::relay_at) {
        mission.take(0);
    }
    return LiveFire::Done;
}

bool TriggerFire::armed(const behaviour::LevelBehaviour& level, int key,
                        const std::string& fire_mode) {
    if (level.spent(key)) {
        return false;
    }

    // What set_off's entry points ask before they act.
    if (fire_mode == "walk") {
        return (level.state(key) & behaviour::ActRules::pad_bit) != 0;
    }
    if (fire_mode == "use" || fire_mode == "prox") {
        // A chain trigger fires once; a gate or switch turns again.
        return !behaviour::ActRules::is_prox_chain(level.act(key)) ||
               level.enabled(key);
    }
    if (fire_mode == "shot_each" || fire_mode == "shot_death") {
        return level.is_damageable(key);
    }
    if (fire_mode == "counter") {
        return level.mission().left() >= behaviour::ActRules::relay_at;
    }
    if (fire_mode == "exit") {
        return true;
    }
    return level.fires(key);
}

std::string TriggerFire::mode(const formats::MapEntity& entity) {
    const std::vector<std::string> modes = TriggerVerifier::modes(
        entity, TriggerVerifier::kind_name(entity), false);
    if (std::find(modes.begin(), modes.end(), "walk") != modes.end()) {
        return "walk";
    }
    const std::string primary = LockNode::primary_of(modes);
    if (!primary.empty()) {
        return primary;
    }
    return "chain";
}

}  // namespace skynet::editor
