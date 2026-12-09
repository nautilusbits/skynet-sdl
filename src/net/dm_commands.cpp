#include "net/dm_commands.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <limits>
#include <optional>
#include <utility>

#include "gameplay/campaign/game_session.h"
#include "gameplay/player/player_controller.h"
#include "net/dm_avatar.h"
#include "net/dm_bots.h"
#include "net/dm_game.h"
#include "net/dm_host.h"
#include "net/dm_level.h"
#include "net/dm_level_blasts.h"
#include "net/dm_text.h"
#include "retroeng/core/command_registry.h"
#include "retroeng/core/log.h"
#include "world/behaviour/level_behaviour.h"

namespace skynet::net {

using dm_text::class_name;
using dm_text::hex5;
using dm_text::num0;
using dm_text::place;
using retroeng::Vec3;
using retroeng::commands::Command;
using retroeng::commands::CommandArgs;
using retroeng::commands::CommandUsageException;

namespace {

constexpr double pi = 3.14159265358979323846;

/// The console's answer, logged too.
std::string logged(std::string text) {
    retroeng::Log::info("Net", text);
    return text;
}

}  // namespace

const std::vector<std::string>& DmCommands::refused() {
    static const std::vector<std::string> names{
        "map", "mission", "restart", "nextlevel", "win", "save", "load"};
    return names;
}

const std::vector<std::string>& DmCommands::cheats() {
    static const std::vector<std::string> names{
        "tp",     "god",   "noclip",  "give",     "arnold", "superuzi",
        "slugs",  "surgery", "health", "armor",   "weapon", "killall",
        "hurt",   "enemies"};
    return names;
}

DmCommands::~DmCommands() { remove(); }

void DmCommands::add(retroeng::commands::CommandRegistry& commands) {
    // A second registration (the same game started again) takes its old
    // commands out first.
    remove();
    registry_ = &commands;
    add_player_commands();
    add_round_commands();
    add_arena_commands();
}

void DmCommands::remove() {
    if (registry_ == nullptr) {
        return;
    }

    for (const char* name : {"players", "face", "class", "say", "newround",
                             "scores", "level", "vehicles", "pickups",
                             "navmesh"}) {
        registry_->remove(name);
    }
    registry_ = nullptr;
}

void DmCommands::add_player_commands() {
    registry_->add(
        "players", "players",
        [this](const CommandArgs&) { return logged(players()); },
        "the deathmatch's players");

    registry_->add(
        "face", "face [id]",
        [this](const CommandArgs& args) {
            // No id: the nearest living player, one in plain sight first (a
            // scripted shot follows the fight).
            return logged(face(args.is_empty() ? nearest()
                                               : args.int_value(0)));
        },
        "turns the view to another player's body (no id: the nearest living "
        "one, in sight first)");

    registry_->add(
        "class", "class [human|terminator]",
        [this](const CommandArgs& args) {
            const std::optional<std::string> word = args.optional_word(0);
            if (!word) {
                return "class: " + class_name(game_.local_class()) +
                       " (human | terminator)";
            }
            const char first = static_cast<char>(std::tolower(
                static_cast<unsigned char>((*word)[0])));
            const DmClass cls = first == 't'   ? DmClass::Terminator
                                : first == 'h' ? DmClass::Human
                                               : throw CommandUsageException();
            game_.set_class(cls);
            return class_name(cls) + " from the next spawn";
        },
        "HUMAN (motion detector) or TERMINATOR (machine vision, no detector; "
        "slower under BALANCED) from the next spawn");
}

void DmCommands::add_round_commands() {
    registry_->add(
        "say", "say <text>",
        [this](const CommandArgs& args) {
            const std::string text = args.rest();
            if (text.empty()) {
                throw CommandUsageException();
            }
            game_.send_chat(text);
            return std::string();
        },
        "a chat line to everybody (T or ENTER in the game)");

    registry_->add(
        "newround", "newround",
        [this](const CommandArgs&) -> std::string {
            return game_.restart() ? "New round"
                                   : "Only the host starts a new round";
        },
        "the host starts the round again (ENTER on the end-of-round screen)");

    registry_->add(
        "scores", "scores [on|off]",
        [this](const CommandArgs& args) {
            game_.show_scores = args.switch_value(0, game_.show_scores);
            return game_.show_scores ? std::string("scoreboard shown")
                                     : std::string("scoreboard on TAB");
        },
        "keeps the scoreboard up (else it shows while TAB is held)");
}

void DmCommands::add_arena_commands() {
    registry_->add(
        "level", "level",
        [this](const CommandArgs&) { return logged(level()); },
        "the arena's own state as this machine has it (step 8)");

    registry_->add(
        "vehicles", "vehicles",
        [this](const CommandArgs&) { return logged(vehicles()); },
        "the arena's jeeps and HKs as the server has them (step 9)");

    registry_->add(
        "pickups", "pickups",
        [this](const CommandArgs&) { return logged(pickups()); },
        "the arena's items as the server lists them");

    registry_->add(
        "navmesh", "navmesh [on|off]",
        [this](const CommandArgs& args) {
            return navmesh(args.optional_word(0));
        },
        "draws the bots' nav mesh and their paths (the host's bots)");
}

std::string DmCommands::players() const {
    std::string text;
    for (const auto& [id, p] : game_.players()) {
        Vec3 at = p.position;
        if (id == game_.local_id()) {
            at = session_.player().position;
        } else if (const auto avatar = game_.avatars().find(id);
                   avatar != game_.avatars().end()) {
            at = avatar->second.position;
        }
        if (!text.empty()) {
            text += '\n';
        }
        text += std::to_string(id) + " " + p.name +
                (id == game_.local_id() ? " (you)" : "") + ": " +
                (p.alive ? "alive" : "dead") + " at " + place(at) + ", " +
                std::to_string(p.frags) + " kills, " +
                std::to_string(p.deaths) + " deaths, " +
                std::to_string(p.points) + " points";
    }
    return text;
}

std::string DmCommands::face(int id) {
    const auto avatar = game_.avatars().find(id);
    if (avatar == game_.avatars().end() || !avatar->second.visible()) {
        return "No player " + std::to_string(id) + " in sight";
    }

    player::PlayerController& p = session_.player();
    const Vec3 to = avatar->second.centre() - p.eye_position();
    p.yaw = std::atan2(-to.x, -to.z);
    p.pitch = std::asin(std::clamp(
        to.y / std::max(to.length(), 1.0f), -1.0f, 1.0f));
    return "facing " + avatar->second.name + " at " +
           place(avatar->second.position) + ", " + num0(to.length()) +
           " units away";
}

std::string DmCommands::level() const {
    behaviour::LevelBehaviour* b = session_.behaviour();
    if (b == nullptr) {
        return "no arena loaded";
    }

    const DmLevelClient* mirror = game_.level_client();
    const std::string role =
        game_.is_host()
            ? "server"
            : mirror != nullptr && !mirror->in_step()
                  ? "client (other map data: not in step)"
                  : "client";
    std::string movers;
    for (const int m : b->movers()) {
        const behaviour::MoverTravel travel = b->mover_progress(m);
        std::string entry = hex5(m) + " " + num0(travel.progress) +
                            "/" + num0(travel.span) +
                            (b->mover_running(m) ? " moving" : "") +
                            (b->enabled(m) ? " on" : "");
        movers += movers.empty() ? entry : ", " + entry;
    }
    if (movers.empty()) {
        movers = "none";
    }
    int broken = 0;
    for (const int off : b->records()) {
        if (b->spent(off)) {
            ++broken;
        }
    }
    return "level (" + role + "): " + std::to_string(broken) +
           " records broken; movers: " + movers;
}

std::string DmCommands::vehicles() const {
    std::string text;
    for (const DmVehicle& v : game_.vehicles()) {
        std::string entry =
            std::to_string(v.key) + ": " +
            (v.kind == missions::VehicleMode::Hk ? "HK" : "jeep") + " at " +
            place(v.position) + " heading " +
            num0(static_cast<double>(v.yaw) * 180.0 / pi) + ", hull " +
            num0(v.hull);
        if (v.wrecked) {
            entry += " (wreck)";
        } else if (v.driver != 0) {
            entry += " driven by " + game_.lines().name_of(v.driver);
        }
        if (v.key == game_.driving()) {
            entry += " (you)";
        }
        text += text.empty() ? entry : "\n" + entry;
    }
    if (text.empty()) {
        text = "no vehicles";
    }
    return text;
}

std::string DmCommands::pickups() const {
    std::string text;
    for (const auto& [key, p] : game_.pickups()) {
        const std::string entry =
            std::to_string(key) + ": " +
            std::to_string(p.sprite >> 7) + "/" +
            std::to_string(p.sprite & 0x7F) + " at " +
            place(p.position) + (p.taken ? " (taken)" : "");
        text += text.empty() ? entry : "\n" + entry;
    }
    if (text.empty()) {
        text = "no items";
    }
    return text;
}

std::string DmCommands::navmesh(const std::optional<std::string>& word) {
    if (word.has_value()) {
        if (retroeng::commands::equals_ignore_case(*word, "on")) {
            game_.nav_view().shown = true;
        } else if (retroeng::commands::equals_ignore_case(*word, "off")) {
            game_.nav_view().shown = false;
        } else {
            throw CommandUsageException();
        }
    }

    return game_.nav_view().status(game_.is_host() ? game_.host()->bots
                                                   : nullptr);
}

int DmCommands::nearest() const {
    const Vec3 eye = session_.player().eye_position();
    int best = std::numeric_limits<int>::min();
    bool best_clear = false;
    float best_distance = 0.0f;
    for (const auto& [id, avatar] : game_.avatars()) {
        if (!avatar.is_alive) {
            continue;
        }
        const bool clear =
            line_clear(session_.world(), eye, avatar.centre(),
                       std::numeric_limits<int>::min());
        const float distance =
            retroeng::distance_squared(avatar.centre(), eye);
        if (best == std::numeric_limits<int>::min() ||
            (clear && !best_clear) ||
            (clear == best_clear && distance < best_distance)) {
            best = id;
            best_clear = clear;
            best_distance = distance;
        }
    }
    return best;
}

void DmCommands::guard(retroeng::commands::CommandRegistry& commands,
                       std::function<bool()> active,
                       std::function<bool()> cheats_allowed) {
    for (const std::string& name : refused()) {
        const std::string refused_name = name;
        const std::function<bool()> is_active = active;
        const auto* found = commands.find(name);
        if (found == nullptr ||
            !retroeng::commands::equals_ignore_case(found->name, name)) {
            continue;
        }
        Command wrapped = *found;
        const auto run = found->run;
        wrapped.run = [refused_name, is_active, run](const CommandArgs& args) {
            if (is_active()) {
                return "'" + refused_name +
                       "' is not allowed in a network game";
            }
            return run(args);
        };
        commands.add(std::move(wrapped));
    }

    for (const std::string& name : cheats()) {
        const std::string cheat_name = name;
        const std::function<bool()> is_active = active;
        const std::function<bool()> allowed = cheats_allowed;
        const auto* found = commands.find(name);
        if (found == nullptr ||
            !retroeng::commands::equals_ignore_case(found->name, name)) {
            continue;
        }
        Command wrapped = *found;
        const auto run = found->run;
        wrapped.run = [cheat_name, is_active, allowed,
                       run](const CommandArgs& args) {
            if (is_active() && !(allowed && allowed())) {
                return "'" + cheat_name +
                       "': the host has not allowed cheats in this network "
                       "game";
            }
            return run(args);
        };
        commands.add(std::move(wrapped));
    }
}

}  // namespace skynet::net
