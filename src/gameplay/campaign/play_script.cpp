#include "gameplay/campaign/play_script.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <memory>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "formats/map_file.h"
#include "world/behaviour/act_rules.h"
#include "world/behaviour/behaviour_model.h"
#include "gameplay/campaign/game_session.h"
#include "gameplay/enemies/enemy.h"
#include "retroeng/core/loop.h"
#include "gameplay/player/player_controller.h"

namespace skynet::campaign {

namespace {

using formats::MapEntity;
using formats::MapEntityVariant;
using retroeng::Vec3;

constexpr float tau = 6.283185307179586f;

const player::PlayerActions& script_keys() {
    static const player::PlayerActions keys = [] {
        player::PlayerActions set;
        set.forward = 0;
        set.back = 1;
        set.left = 2;
        set.right = 3;
        set.run = 4;
        set.jump = 5;
        set.crouch = 6;
        return set;
    }();
    return keys;
}

const weapons::WeaponInput& idle_weapons() {
    static const weapons::WeaponInput idle;
    return idle;
}

float number(const std::string& text) {
    std::size_t used = 0;
    const float value = std::stof(text, &used);
    if (used != text.size()) {
        throw std::invalid_argument("not a number: " + text);
    }
    return value;
}

int integer(const std::string& text) {
    std::size_t used = 0;
    const int value = std::stoi(text, &used);
    if (used != text.size()) {
        throw std::invalid_argument("not a number: " + text);
    }
    return value;
}

int offset(const std::string& text) {
    const bool hex = text.size() > 2 && text[0] == '0' &&
                     (text[1] == 'x' || text[1] == 'X');
    return hex ? std::stoi(text.substr(2), nullptr, 16) : integer(text);
}

std::string lower(std::string text) {
    for (char& c : text) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return text;
}

bool flag_on(const std::string& word) {
    return word == "on" || word == "1" || word == "yes";
}

const char* phase_text(SessionPhase phase) {
    switch (phase) {
        case SessionPhase::Playing:
            return "playing";
        case SessionPhase::Complete:
            return "complete";
        case SessionPhase::Failed:
            return "failed";
        case SessionPhase::CampaignOver:
            return "campaignover";
    }
    return "playing";
}

std::string check(GameSession& session, const std::string& what) {
    if (what == "map") {
        return std::to_string(session.map_number());
    }
    if (what == "mission") {
        return session.mission() ? std::to_string(session.mission()->number)
                                 : "-";
    }
    if (what == "left") {
        return std::to_string(session.progress().left());
    }
    if (what == "phase") {
        return phase_text(session.phase());
    }
    if (what == "alive") {
        return session.soldier().alive() ? "yes" : "no";
    }
    throw std::invalid_argument("unknown check " + what);
}

void ticks(GameSession& session, float seconds, bool use = false) {
    const int count =
        std::max(1, static_cast<int>(
                        std::lround(seconds * GameSession::ticks_per_second)));
    for (int i = 0; i < count; ++i) {
        session.tick(retroeng::TickInput{}, script_keys(), idle_weapons(),
                     use && i == 0);
    }
}

const MapEntity& require_record(GameSession& session, int off) {
    const formats::MapFile* map = session.map_file();
    const MapEntity* entity =
        map != nullptr ? map->try_get_entity_at(off) : nullptr;
    if (entity == nullptr) {
        char text[96];
        std::snprintf(text, sizeof(text), "no record 0x%05x on MAP.%03d", off,
                      session.map_number());
        throw std::logic_error(text);
    }
    return *entity;
}

void face(GameSession& session, const Vec3& feet, const Vec3& at) {
    player::PlayerController& body = session.player();
    const Vec3 to = at - (feet + Vec3{0.0f, player::PlayerController::eye_height,
                                      0.0f});
    const float flat = std::sqrt(to.x * to.x + to.z * to.z);
    const float yaw = flat > 0.1f ? std::atan2(-to.x, -to.z) : body.yaw;
    body.spawn(feet, yaw);
    const float length = to.length();
    if (length > 0.1f) {
        body.pitch =
            std::asin(std::clamp(to.y / length, -1.0f, 1.0f));
    }
}

/// Stands the soldier by a record with his eye near it: a free spot on a ring
/// around it from which the crosshair sees it (a mesh: the ray strikes its
/// triangles), facing it; a sprite (a gate) with nothing free around takes the
/// eye on it, as the behaviour tests do.
void use_record(GameSession& session, int off) {
    const MapEntity& entity = require_record(session, off);
    const Vec3 at = behaviour::BehaviourModel::position(entity);
    const bool mesh = entity.variant() == MapEntityVariant::Mesh;
    const float mesh_rings[] = {40.0f, 70.0f, 110.0f};
    const float sprite_rings[] = {0.0f, 25.0f, 50.0f};

    std::optional<Vec3> best;
    for (int r = 0; r < 3 && !best; ++r) {
        const float ring = mesh ? mesh_rings[r] : sprite_rings[r];
        const int spots = ring > 0.0f ? 8 : 1;
        for (int i = 0; i < spots && !best; ++i) {
            const float angle = tau * static_cast<float>(i) / 8.0f;
            const Vec3 spot =
                at + Vec3{std::cos(angle) * ring, 0.0f, std::sin(angle) * ring};
            // On the floor under the spot (a button's eye level: its own
            // height).
            Vec3 feet =
                mesh ? spot - Vec3{0.0f, player::PlayerController::eye_height,
                                   0.0f}
                     : spot;
            retroeng::physics::Hit floor;
            if (session.world().raycast(spot + Vec3{0.0f, 60.0f, 0.0f},
                                        Vec3{0.0f, -1.0f, 0.0f}, 400.0f, floor)) {
                feet = mesh ? feet : floor.point + Vec3::unit_y();
            }

            const Vec3 eye =
                feet + Vec3{0.0f, player::PlayerController::eye_height, 0.0f};
            if (session.world().overlaps(session.player().body(),
                                         feet + Vec3::unit_y())) {
                continue;
            }

            const Vec3 to = at - eye;
            bool reach = false;
            if (mesh) {
                retroeng::physics::Hit hit;
                reach = session.world().raycast(eye, to, to.length() + 1.0f,
                                                hit) &&
                        hit.owner == off;
            } else {
                reach = to.length() <= behaviour::ActRules::prox_gate_radius +
                                           behaviour::ActRules::player_radius;
            }
            if (reach) {
                best = feet;
            }
        }
    }

    const Vec3 place =
        best ? *best
             : at - Vec3{0.0f, player::PlayerController::eye_height, 0.0f};
    face(session, place, at);
    ticks(session, 1.0f / static_cast<float>(GameSession::ticks_per_second),
          true);
    ticks(session, 0.5f);
}

/// The feet `distance` from the nearest live robot named `name`, on open floor
/// with a clear line to it (its facing side first, then round it), the soldier
/// looking at it.
void meet(GameSession& session, const std::string& name, float distance) {
    enemies::Enemy* robot = nullptr;
    if (session.robots() != nullptr) {
        const std::string wanted = lower(name);
        float closest = 0.0f;
        for (enemies::Enemy* candidate : session.robots()->active()) {
            if (candidate == nullptr ||
                lower(candidate->name()).find(wanted) == std::string::npos) {
                continue;
            }
            const float away = retroeng::distance(candidate->position(),
                                                  session.player().position);
            if (robot == nullptr || away < closest) {
                robot = candidate;
                closest = away;
            }
        }
    }
    if (robot == nullptr) {
        char text[128];
        std::snprintf(text, sizeof(text),
                      "no live robot named %s on MAP.%03d", name.c_str(),
                      session.map_number());
        throw std::logic_error(text);
    }

    const Vec3 chest =
        robot->position() + Vec3{0.0f, enemies::Enemy::aim_height, 0.0f};
    std::optional<Vec3> best;
    for (int i = 0; i < 16 && !best; ++i) {
        // The robot looks along -Z turned by its yaw (the soldier's
        // convention); then round it.
        const float turn = tau * (static_cast<float>((i + 1) / 2) / 16.0f) *
                           (i % 2 == 0 ? 1.0f : -1.0f);
        const Vec3 dir =
            player::PlayerController::direction(robot->yaw() + turn, 0.0f);
        Vec3 feet =
            robot->position() + Vec3{dir.x, 0.0f, dir.z} * distance;
        retroeng::physics::Hit floor;
        if (!session.world().raycast(feet + Vec3{0.0f, 200.0f, 0.0f},
                                     Vec3{0.0f, -1.0f, 0.0f}, 600.0f, floor)) {
            continue;
        }

        feet = floor.point + Vec3::unit_y();
        const Vec3 eye =
            feet + Vec3{0.0f, player::PlayerController::eye_height, 0.0f};
        const Vec3 to = chest - eye;
        retroeng::physics::Hit hit;
        if (!session.world().overlaps(session.player().body(), feet) &&
            !session.world().raycast(eye, retroeng::normalize(to),
                                     to.length(), hit)) {
            best = feet;
        }
    }

    const Vec3 place =
        best ? *best
             : robot->position() +
                   player::PlayerController::direction(robot->yaw(), 0.0f) *
                       distance;
    face(session, place, chest);
    ticks(session, 0.5f);
}

/// Puts the feet on a record's mesh — the lowest of its faces under a ray down
/// through its origin where the body fits (a corridor piece's floor, not its
/// roof) — and lets him stand there for a second.
void stand(GameSession& session, int off) {
    const Vec3 at = behaviour::BehaviourModel::position(require_record(session, off));
    const float lifts[] = {32.0f, 100.0f, 200.0f, 300.0f, 400.0f};
    Vec3 feet = at;
    for (float lift : lifts) {
        retroeng::physics::Hit hit;
        if (session.world().raycast(at + Vec3{0.0f, lift, 0.0f},
                                    Vec3{0.0f, -1.0f, 0.0f}, lift + 200.0f, hit) &&
            hit.owner == off &&
            !session.world().overlaps(session.player().body(),
                                      hit.point + Vec3{0.0f, 2.0f, 0.0f})) {
            feet = hit.point + Vec3{0.0f, 2.0f, 0.0f};
            break;
        }
    }

    session.player().spawn(feet, session.player().yaw);
    ticks(session, 1.0f);
}

std::string rounded(float value) {
    char text[32];
    std::snprintf(text, sizeof(text), "%.0f",
                  static_cast<double>(std::lround(value)));
    return text;
}

std::optional<std::string> run_step(
    GameSession& session, const std::vector<std::string>& words,
    const std::function<void(const std::string&)>& log) {
    const std::string& step = words.at(0);
    if (step == "mission") {
        const int number = integer(words.at(1));
        const std::optional<missions::Mission> mission =
            session.table().by_number(number);
        if (!mission) {
            throw std::logic_error("no mission " + words.at(1));
        }
        session.start_mission(*mission);
        return std::nullopt;
    }
    if (step == "map") {
        session.start_at(integer(words.at(1)));
        return std::nullopt;
    }
    if (step == "use") {
        use_record(session, offset(words.at(1)));
        return std::nullopt;
    }
    if (step == "stand") {
        stand(session, offset(words.at(1)));
        return std::nullopt;
    }
    if (step == "goto") {
        const std::string& values = words.at(1);
        std::vector<float> point;
        std::size_t start = 0;
        while (true) {
            const std::size_t comma = values.find(',', start);
            point.push_back(number(values.substr(
                start, comma == std::string::npos ? std::string::npos
                                                  : comma - start)));
            if (comma == std::string::npos) {
                break;
            }
            start = comma + 1;
        }
        if (point.size() < 3) {
            throw std::invalid_argument("goto needs x,y,z");
        }
        const float yaw = words.size() > 2
                              ? number(words.at(2)) * 3.14159265358979323846f /
                                    180.0f
                              : session.player().yaw;
        session.player().spawn(Vec3{point[0], point[1], point[2]}, yaw);
        ticks(session, 0.5f);
        return std::nullopt;
    }
    if (step == "shoot") {
        const int off = offset(words.at(1));
        Damageable* target = session.weapons().targets().by_owner(off);
        if (target == nullptr) {
            char text[64];
            std::snprintf(text, sizeof(text), "0x%05x is no target", off);
            throw std::logic_error(text);
        }
        target->take_damage(Damage{number(words.at(2)), DamageKind::Direct,
                                   target->centre(), true});
        ticks(session, 0.5f);
        return std::nullopt;
    }
    if (step == "wait") {
        ticks(session, number(words.at(1)));
        return std::nullopt;
    }
    if (step == "look") {
        session.player().yaw =
            number(words.at(1)) * 3.14159265358979323846f / 180.0f;
        session.player().pitch =
            words.size() > 2
                ? number(words.at(2)) * 3.14159265358979323846f / 180.0f
                : 0.0f;
        return std::nullopt;
    }
    if (step == "noclip") {
        session.player().noclip = flag_on(words.at(1));
        return std::nullopt;
    }
    if (step == "god") {
        session.soldier().god = flag_on(words.at(1));
        return std::nullopt;
    }
    if (step == "hurt") {
        session.soldier().hurt(number(words.at(1)));
        return std::nullopt;
    }
    if (step == "robots") {
        if (session.robots() != nullptr && log) {
            for (const std::unique_ptr<enemies::Enemy>& robot :
                 session.robots()->all()) {
                if (!robot) {
                    continue;
                }
                const Vec3& feet = robot->position();
                char text[256];
                std::snprintf(
                    text, sizeof(text),
                    "  %s type %d hp %s marker 0x%05x feet %s,%s,%s%s",
                    robot->name().c_str(), robot->type_index(),
                    rounded(robot->hp()).c_str(),
                    static_cast<unsigned>(robot->marker_offset()),
                    rounded(feet.x).c_str(), rounded(feet.y).c_str(),
                    rounded(feet.z).c_str(),
                    robot->alive() ? "" : " (gone)");
                log(text);
            }
        }
        return std::nullopt;
    }
    if (step == "meet") {
        meet(session, words.at(1),
             words.size() > 2 ? number(words.at(2)) : 400.0f);
        return std::nullopt;
    }
    if (step == "until") {
        const float seconds = number(words.at(3));
        const int limit = static_cast<int>(
            std::lround(seconds * GameSession::ticks_per_second));
        const std::string wanted = lower(words.at(2));
        for (int i = 0; i < limit; ++i) {
            if (check(session, words.at(1)) == wanted) {
                if (log) {
                    char text[128];
                    std::snprintf(
                        text, sizeof(text), "  after %.2f s; health %s",
                        static_cast<double>(i) /
                            GameSession::ticks_per_second,
                        rounded(session.soldier().health).c_str());
                    log(text);
                }
                return std::nullopt;
            }
            ticks(session, 1.0f /
                               static_cast<float>(
                                   GameSession::ticks_per_second));
        }
        if (check(session, words.at(1)) == wanted) {
            return std::nullopt;
        }
        return words.at(1) + " not " + words.at(2) + " within " + words.at(3) +
               " s, got " + check(session, words.at(1));
    }
    if (step == "expect") {
        const std::string got = check(session, words.at(1));
        if (got == lower(words.at(2))) {
            return std::nullopt;
        }
        return "expected " + words.at(1) + " " + words.at(2) + ", got " + got;
    }

    throw std::invalid_argument("unknown step " + step);
}

}  // namespace

PlayScript PlayScript::parse(const std::vector<std::string>& lines) {
    PlayScript script;
    int number = 0;
    for (const std::string& raw : lines) {
        ++number;
        const std::size_t comment = raw.find('#');
        std::string line =
            comment == std::string::npos ? raw : raw.substr(0, comment);
        std::istringstream words(line);
        Step step;
        step.line = number;
        std::string word;
        while (words >> word) {
            step.words.push_back(word);
        }
        if (!step.words.empty()) {
            script.steps_.push_back(std::move(step));
        }
    }
    return script;
}

PlayScript PlayScript::load(const std::string& path) {
    std::ifstream file(path);
    if (!file) {
        throw std::runtime_error("cannot read the play script " + path);
    }
    std::vector<std::string> lines;
    std::string line;
    while (std::getline(file, line)) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        lines.push_back(line);
    }
    return parse(lines);
}

std::vector<std::string> PlayScript::run(
    GameSession& session,
    const std::function<void(const std::string&)>& log) const {
    std::vector<std::string> failures;
    session.soldier().god = true;
    for (const Step& step : steps_) {
        if (log) {
            std::string line = "> ";
            for (std::size_t i = 0; i < step.words.size(); ++i) {
                if (i > 0) {
                    line += ' ';
                }
                line += step.words[i];
            }
            log(line);
        }
        try {
            if (const std::optional<std::string> failure =
                    run_step(session, step.words, log)) {
                failures.push_back("line " + std::to_string(step.line) + ": " +
                                   *failure);
                if (log) {
                    log("  FAIL " + *failure);
                }
            }
        } catch (const std::logic_error& e) {
            failures.push_back("line " + std::to_string(step.line) + ": " +
                               e.what());
            if (log) {
                log(std::string("  FAIL ") + e.what());
            }
        }
    }
    return failures;
}

}  // namespace skynet::campaign
