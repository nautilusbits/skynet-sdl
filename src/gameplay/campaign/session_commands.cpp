// Port of SkyNet.Game/DevTools/SessionCommands.cs.

#include "gameplay/campaign/session_commands.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <iomanip>
#include <locale>
#include <memory>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "retroeng/core/command_args.h"
#include "retroeng/core/command_registry.h"
#include "formats/bsa.h"
#include "formats/game_data.h"
#include "gameplay/campaign/game_session.h"
#include "gameplay/enemies/robot_nav.h"
#include "assets/missions/mission_table.h"
#include "assets/mods/mod_content.h"
#include "assets/mods/mod_maps.h"
#include "gameplay/weapons/damage.h"
#include "gameplay/weapons/inventory.h"
#include "gameplay/weapons/weapon_data.h"

namespace skynet::campaign {

namespace {

using campaign::GameSession;
using retroeng::commands::Command;
using retroeng::commands::CommandArgs;
using retroeng::commands::CommandRegistry;
using retroeng::commands::CommandUsageException;
using weapons::Inventory;
using weapons::WeaponTable;

/// "arnold": records 0..11 (DOS's list at 0x4350c, not the super UZI).
constexpr int arnold_last = 11;
/// A kill that no robot outlives.
constexpr float kill_points = 1e7f;

constexpr const char* const cheats_text[] = {
    "DOS cheat codes (CHEAT.PRS; DOS took them after Alt+\\), each also a "
    "command:",
    "  willnotstop (csej) god  -  arnold (cskydere) every weapon  -  "
    "superuzi (cskyder)",
    "  slugs (ckugler) ammo  -  surgery (cfalck) health and armour  -  "
    "illbeback (cbane) next mission",
    "  win (cslut) mission complete  -  showspawns (cfyr) the robots  -  "
    "whoami (chvem) your name",
    "  clearautomap (ckort) the automap forgets what was seen",
    "  navmesh [on|off] draws the walkers' nav meshes and paths ",
};

std::string join(const std::vector<std::string>& parts, std::string_view sep) {
    std::string out;
    for (std::size_t i = 0; i < parts.size(); ++i) {
        if (i > 0) {
            out += sep;
        }
        out += parts[i];
    }
    return out;
}

/// The "0" format: no decimals, half away from zero.
std::string fixed0(float value) {
    return std::to_string(static_cast<long long>(std::llround(value)));
}

std::string fixed3(int value) {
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

/// Digits only, as NumberStyles::None parses a map number.
bool parse_number(std::string_view text, int& value) {
    if (text.empty()) {
        return false;
    }
    long long parsed = 0;
    for (const char c : text) {
        if (c < '0' || c > '9') {
            return false;
        }
        parsed = parsed * 10 + (c - '0');
        if (parsed > 2147483647LL) {
            return false;
        }
    }
    value = static_cast<int>(parsed);
    return true;
}

bool has_map_prefix(std::string_view name) {
    return name.size() >= 4 &&
           retroeng::commands::ascii_lower(name.substr(0, 4)) == "map.";
}

float degrees(float radians) { return radians * 180.0f / 3.14159265358979323846f; }
float radians(float degrees) {
    return degrees * 3.14159265358979323846f / 180.0f;
}

std::string phase_name(campaign::SessionPhase phase) {
    switch (phase) {
        case campaign::SessionPhase::Playing:
            return "Playing";
        case campaign::SessionPhase::Complete:
            return "Complete";
        case campaign::SessionPhase::Failed:
            return "Failed";
        case campaign::SessionPhase::CampaignOver:
            return "CampaignOver";
    }
    return "Playing";
}

std::string mission_name(const GameSession& s) {
    return s.mission() ? std::to_string(s.mission()->number) : "-";
}

std::string name_of(const Inventory& inventory, int record) {
    const auto& table = inventory.table().weapons;
    if (record >= 0 && record < static_cast<int>(table.size())) {
        return table[static_cast<std::size_t>(record)].name;
    }
    return "record " + std::to_string(record);
}

std::string body(const campaign::Soldier& soldier) {
    return "health " + fixed0(soldier.health) + " / " +
           fixed0(campaign::Soldier::max_health) + ", armour " +
           fixed0(soldier.armour * 100.0f) + " %";
}

int arnold(Inventory& inventory) {
    const int count = static_cast<int>(inventory.table().weapons.size());
    const int last = std::min(arnold_last, count - 1);
    for (int r = 0; r <= last; ++r) {
        inventory.grant(r);
    }

    int owned = 0;
    for (int r = 0; r < count; ++r) {
        if (inventory.owns(r)) {
            ++owned;
        }
    }
    return owned;
}

int fill_ammo(Inventory& inventory) {
    const auto& pools = inventory.table().pools;
    int added = 0;
    for (int p = 0; p < static_cast<int>(pools.size()); ++p) {
        added += inventory.add_ammo(p, pools[static_cast<std::size_t>(p)].max);
    }
    return added;
}

/// DOS's handler: record 12 owned and selected, its pool filled.
std::string super_uzi(Inventory& inventory) {
    const int record = WeaponTable::super_uzi;
    inventory.grant(record);
    const auto& weapons = inventory.table().weapons;
    const auto& pools = inventory.table().pools;
    if (record < static_cast<int>(weapons.size())) {
        const int pool = weapons[static_cast<std::size_t>(record)].pool;
        if (pool >= 0 && pool < static_cast<int>(pools.size())) {
            inventory.add_ammo(pool, pools[static_cast<std::size_t>(pool)].max);
        }
    }
    inventory.select(record);
    return name_of(inventory, record) + ": " +
           std::to_string(inventory.ammo_for(record)) + " rounds";
}

/// A command of the map: run on the session, or not_in_map.
template <typename F>
std::string in_map(GameSession& session, F&& run) {
    if (session.map_file() == nullptr) {
        return SessionCommands::not_in_map;
    }
    return run(session);
}

std::vector<std::string> on_off(int index) {
    return index == 0 ? std::vector<std::string>{"on", "off"}
                      : std::vector<std::string>{};
}

std::vector<std::string> weapon_records(int index) {
    std::vector<std::string> words{"all", "ammo", "super"};
    if (index == 0) {
        for (int r = 0; r <= WeaponTable::super_uzi; ++r) {
            words.push_back(std::to_string(r));
        }
    }
    return words;
}

std::string give(GameSession& session, const CommandArgs& args) {
    Inventory& inventory = session.weapons().inventory();
    if (args.is_empty()) {
        std::vector<std::string> owned;
        const int count = static_cast<int>(inventory.table().weapons.size());
        for (int r = 0; r < count; ++r) {
            if (inventory.owns(r)) {
                owned.push_back(name_of(inventory, r));
            }
        }
        return "Owned: " + join(owned, ", ");
    }

    const std::string what = args.rest();
    const std::string lower = retroeng::commands::ascii_lower(what);
    if (lower == "all") {
        arnold(inventory);
        inventory.grant(WeaponTable::super_uzi);
        fill_ammo(inventory);
        return "Every weapon, every pool full";
    }
    if (lower == "ammo") {
        return "Every ammo pool full (" + std::to_string(fill_ammo(inventory)) +
               " rounds added)";
    }
    if (lower == "super" || lower == "superuzi") {
        return super_uzi(inventory);
    }

    int record = -1;
    if (CommandArgs::try_int(what, record)) {
        // Taken as typed; validated below.
    } else {
        const int count = std::min<int>(
            static_cast<int>(inventory.table().weapons.size()),
            WeaponTable::super_uzi + 1);
        for (int r = 0; r < count; ++r) {
            if (retroeng::commands::equals_ignore_case(name_of(inventory, r),
                                                       what)) {
                record = r;
                break;
            }
        }
    }

    if (record < 0 || record > WeaponTable::super_uzi ||
        record >= static_cast<int>(inventory.table().weapons.size())) {
        return "Unknown weapon '" + what + "' (a record 0-" +
               std::to_string(WeaponTable::super_uzi) + " or a name)";
    }

    inventory.grant(record);
    const auto& weapons = inventory.table().weapons;
    const auto& pools = inventory.table().pools;
    const int pool = weapons[static_cast<std::size_t>(record)].pool;
    if (pool >= 0 && pool < static_cast<int>(pools.size())) {
        inventory.add_ammo(pool, pools[static_cast<std::size_t>(pool)].max);
    }
    return name_of(inventory, record);
}

/// Where the soldier is, and the command line that starts there.
///
///   MAP.210 mission 1 feet 1200 64 -3400 yaw 90 pitch 0
///   --map 210 --pos 1200,139,-3400 --yaw 90
std::string pos(GameSession& session) {
    const player::PlayerController& p = session.player();
    const retroeng::Vec3 eye = p.position + retroeng::Vec3{0.0f, p.eye, 0.0f};
    std::string out = "MAP." + fixed3(session.map_number()) + " mission " +
                      mission_name(session) + " feet " + fixed0(p.position.x) +
                      " " + fixed0(p.position.y) + " " +
                      fixed0(p.position.z) + " yaw " + fixed0(degrees(p.yaw)) +
                      " pitch " + fixed0(degrees(p.pitch));
    if (p.noclip) {
        out += " (noclip)";
    }
    out += "\n";
    out += "--map " + std::to_string(session.map_number()) + " --pos " +
           fixed0(eye.x) + "," + fixed0(eye.y) + "," + fixed0(eye.z) +
           " --yaw " + fixed0(degrees(p.yaw));
    return out;
}

std::string teleport(GameSession& session, const CommandArgs& args) {
    const retroeng::Vec3 feet{args.float_value(0), args.float_value(1),
                              args.float_value(2)};
    const std::optional<float> requested = args.optional_float(3);
    const float yaw = requested ? radians(*requested) : session.player().yaw;
    const float pitch = session.player().pitch;
    session.player().spawn(feet, yaw);
    session.player().pitch = pitch;
    return "feet " + fixed0(feet.x) + " " + fixed0(feet.y) + " " +
           fixed0(feet.z) + " yaw " + fixed0(degrees(yaw));
}

std::string look(GameSession& session, const CommandArgs& args) {
    session.player().yaw = radians(args.float_value(0));
    if (const std::optional<float> pitch = args.optional_float(1, -90.0f, 90.0f)) {
        session.player().pitch = radians(*pitch);
    }
    return "yaw " + fixed0(degrees(session.player().yaw)) + " pitch " +
           fixed0(degrees(session.player().pitch));
}

std::string kill_all(GameSession& session) {
    std::vector<enemies::Enemy*> robots =
        session.robots() != nullptr ? session.robots()->active()
                                    : std::vector<enemies::Enemy*>{};
    for (enemies::Enemy* robot : robots) {
        Damage damage;
        damage.points = kill_points;
        damage.kind = DamageKind::Direct;
        damage.point = robot->position();
        damage.scaled = false;
        robot->take_damage(damage);
    }

    const auto dead = std::count_if(
        robots.begin(), robots.end(),
        [](const enemies::Enemy* robot) { return !robot->alive(); });
    return "Killed " + std::to_string(dead) + " of " +
           std::to_string(robots.size()) + " robots";
}

std::string enemies_text(GameSession& session) {
    const std::vector<std::unique_ptr<enemies::Enemy>>* all =
        session.robots() != nullptr ? &session.robots()->all() : nullptr;
    const int total = all != nullptr ? static_cast<int>(all->size()) : 0;
    int alive = 0;
    std::vector<std::string> lines;
    if (all != nullptr) {
        for (const std::unique_ptr<enemies::Enemy>& robot : *all) {
            if (robot->alive()) {
                ++alive;
            }
            std::ostringstream line;
            line.imbue(std::locale::classic());
            line << "  " << std::left << std::setw(12) << robot->name()
                 << " marker 0x" << hex5(robot->marker_offset()) << " at "
                 << fixed0(robot->position().x) << " "
                 << fixed0(robot->position().y) << " "
                 << fixed0(robot->position().z) << " hp "
                 << fixed0(robot->hp());
            if (!robot->alive()) {
                line << " (gone)";
            }
            lines.push_back(line.str());
        }
    }

    std::string out = std::to_string(alive) + " of " + std::to_string(total) +
                      " robots alive";
    for (const std::string& line : lines) {
        out += "\n" + line;
    }
    return out;
}

/// "moon": the state, or a hit, the fall or the moon back at rest (the map's
/// load does that too).
std::string moon_text(NightMoon& moon, const std::optional<std::string>& what) {
    if (!moon.shown()) {
        return moon.describe();
    }

    if (what) {
        const std::string lower = retroeng::commands::ascii_lower(*what);
        if (lower == "hit") {
            moon.hit();
        } else if (lower == "fall") {
            moon.fall();
        } else if (lower == "reset") {
            moon.reset(MoonSky::Shown);
        } else {
            throw CommandUsageException();
        }
    }

    return moon.describe();
}

std::string objectives_text(GameSession& session) {
    if (!session.mission()) {
        return "No mission";
    }

    const behaviour::MissionProgress& p = session.progress();
    return "Mission " + std::to_string(session.mission()->number) + ": " +
           std::to_string(p.left()) + " of " + std::to_string(p.total()) +
           " objectives left" + (p.complete() ? ", complete" : "") +
           (p.failed() ? ", failed" : "") + "; phase " +
           phase_name(session.phase());
}

}  // namespace

// ---------------------------------------------------------------- maps and missions

std::vector<int> SessionCommands::map_numbers(GameSession& session) {
    std::vector<int> numbers;
    if (std::unique_ptr<formats::BsaArchive> archive =
            session.data().open_map_archive()) {
        for (const formats::BsaEntry& entry : archive->entries()) {
            if (has_map_prefix(entry.name)) {
                int number = -1;
                if (parse_number(std::string_view(entry.name).substr(4),
                                 number)) {
                    numbers.push_back(number);
                }
            }
        }
    }

    const std::vector<int> mods =
        mods::ModMaps::numbers(mods::ModContent::files().get());
    numbers.insert(numbers.end(), mods.begin(), mods.end());

    std::sort(numbers.begin(), numbers.end());
    numbers.erase(std::unique(numbers.begin(), numbers.end()), numbers.end());
    return numbers;
}

void SessionCommands::register_commands(
    CommandRegistry& registry, std::function<GameSession&()> session,
    std::function<void()> started) {
    const auto session_fn =
        std::make_shared<std::function<GameSession&()>>(std::move(session));
    const auto started_fn =
        std::make_shared<std::function<void()>>(std::move(started));
    const auto S = [session_fn]() -> GameSession& { return (*session_fn)(); };
    const auto Started = [started_fn]() {
        if (*started_fn) {
            (*started_fn)();
        }
    };

    const auto add = [&registry](std::string name, std::string usage,
                                 std::function<std::string(const CommandArgs&)>
                                     run,
                                 std::string help = {},
                                 std::vector<std::string> aliases = {},
                                 std::function<std::vector<std::string>(int)>
                                     arguments = {}) {
        Command command;
        command.name = std::move(name);
        command.usage = std::move(usage);
        command.run = std::move(run);
        command.help = std::move(help);
        command.aliases = std::move(aliases);
        command.arguments = std::move(arguments);
        registry.add(std::move(command));
    };

    add("cheats", "cheats",
        [](const CommandArgs&) {
            std::vector<std::string> lines;
            for (const char* line : cheats_text) {
                lines.push_back(line);
            }
            return join(lines, "\n");
        },
        "the DOS cheat codes");

    add("maps", "maps",
        [S](const CommandArgs&) {
            const std::vector<int> maps = map_numbers(S());
            std::vector<std::string> words;
            words.reserve(maps.size());
            for (const int number : maps) {
                words.push_back(fixed3(number));
            }
            return std::to_string(maps.size()) + " maps: " + join(words, " ");
        },
        "the maps in the data");

    add("map", "map <NNN | MAP.NNN>",
        [S, Started](const CommandArgs& args) {
            GameSession& session = S();
            if (args.is_empty()) {
                return session.map_file() != nullptr
                           ? std::string("MAP.") +
                                 fixed3(session.map_number()) + ", mission " +
                                 mission_name(session)
                           : std::string(not_in_map);
            }

            std::string word = args.word(0);
            if (has_map_prefix(word)) {
                word = word.substr(4);
            }
            int number = 0;
            if (!parse_number(word, number)) {
                throw CommandUsageException();
            }

            const std::vector<int> maps = map_numbers(session);
            if (std::find(maps.begin(), maps.end(), number) == maps.end()) {
                return "No MAP." + fixed3(number) + " in " +
                       session.data().map_archive();
            }

            session.start_at(number);
            Started();
            return "MAP." + fixed3(number) + ", mission " +
                   mission_name(session);
        },
        "plays the map (in the mission of its decade)",
        {}, [S](int index) {
            std::vector<std::string> numbers;
            if (index == 0) {
                for (const int number : map_numbers(S())) {
                    numbers.push_back(std::to_string(number));
                }
            }
            return numbers;
        });

    add("mission", "mission <n>",
        [S, Started](const CommandArgs& args) {
            GameSession& session = S();
            const int number = args.int_value(0, 0);
            const std::optional<missions::Mission> mission =
                session.table().by_number(number);
            if (!mission) {
                std::vector<std::string> numbers;
                for (const missions::Mission& row :
                     session.table().missions()) {
                    numbers.push_back(std::to_string(row.number));
                }
                return "No mission " + std::to_string(number) + " (missions " +
                       join(numbers, " ") + ")";
            }

            session.start_mission(*mission);
            Started();
            return "Mission " + std::to_string(number) + ": MAP." +
                   fixed3(mission->start_map);
        },
        "starts mission n from its first map", {}, [S](int index) {
            std::vector<std::string> numbers;
            if (index == 0) {
                for (const missions::Mission& mission : S().table().missions()) {
                    numbers.push_back(std::to_string(mission.number));
                }
            }
            return numbers;
        });

    add("restart", "restart",
        [S, Started](const CommandArgs&) {
            return in_map(S(), [Started](GameSession& session) {
                session.restart_mission();
                Started();
                return std::string("Mission restarted");
            });
        },
        "RESTART MISSION");

    add("nextlevel", "nextlevel",
        [S, Started](const CommandArgs&) {
            GameSession& session = S();
            if (!session.mission()) {
                return std::string("Not in a mission");
            }
            const std::optional<missions::Mission> next =
                session.table().after(*session.mission());
            if (!next) {
                return std::string("The last mission");
            }

            session.start_mission(*next);
            Started();
            return "Mission " + std::to_string(next->number) + ": MAP." +
                   fixed3(next->start_map);
        },
        "the next mission", {"illbeback", "cbane"});

    add("win", "win",
        [S](const CommandArgs&) {
            return in_map(S(), [](GameSession& session) {
                return std::string(session.complete_mission() ? "Mission complete"
                                                              : "Not now");
            });
        },
        "MISSION COMPLETE", {"cslut"});

    add("pos", "pos",
        [S](const CommandArgs&) {
            return in_map(S(), [](GameSession& session) { return pos(session); });
        },
        "where the soldier stands, and the options that start there", {"where"});

    add("tp", "tp <x> <y> <z> [yaw]",
        [S](const CommandArgs& args) {
            return in_map(S(), [&args](GameSession& session) {
                return teleport(session, args);
            });
        },
        "puts the feet there (world units)", {"teleport"});

    add("look", "look <yaw> [pitch]",
        [S](const CommandArgs& args) {
            return in_map(
                S(), [&args](GameSession& session) { return look(session, args); });
        },
        "turns the view (degrees)");

    add("god", "god [on|off]",
        [S](const CommandArgs& args) {
            return in_map(S(), [&args](GameSession& session) {
                session.soldier().god =
                    args.switch_value(0, session.soldier().god);
                return std::string("god ") +
                       (session.soldier().god ? "on" : "off");
            });
        },
        "no damage", {"willnotstop", "csej"}, on_off);

    add("noclip", "noclip [on|off]",
        [S](const CommandArgs& args) {
            return in_map(S(), [&args](GameSession& session) {
                session.player().noclip =
                    args.switch_value(0, session.player().noclip);
                session.player().velocity = retroeng::Vec3{0.0f, 0.0f, 0.0f};
                return std::string("noclip ") +
                       (session.player().noclip ? "on" : "off");
            });
        },
        "flies through walls", {"fly"}, on_off);

    add("give", "give [all | ammo | super | <record> | <name>]",
        [S](const CommandArgs& args) {
            return in_map(S(), [&args](GameSession& session) {
                return give(session, args);
            });
        },
        "a weapon or ammo (no argument: what is owned)", {}, weapon_records);

    add("arnold", "arnold",
        [S](const CommandArgs&) {
            return in_map(S(), [](GameSession& session) {
                return "Every weapon (" +
                       std::to_string(arnold(session.weapons().inventory())) +
                       " owned)";
            });
        },
        "every weapon", {"cskydere"});

    add("whoami", "whoami",
        [S](const CommandArgs&) {
            return S().pilot().expand(who_am_i);
        },
        "the player's name (DOS's \"You are #N.\")", {"chvem"});

    add("clearautomap", "clearautomap",
        [S](const CommandArgs&) {
            return in_map(S(), [](GameSession& session) {
                session.seen().clear();
                return std::string(automap_cleared);
            });
        },
        "the automap forgets what was seen", {"ckort"});

    add("navmesh", "navmesh [on|off]",
        [S](const CommandArgs& args) {
            GameSession& session = S();
            session.map_robots().set_show_nav(
                args.switch_value(0, session.map_robots().show_nav()));
            const enemies::RobotNav* nav =
                session.robots() != nullptr ? session.robots()->nav()
                                            : nullptr;
            const char* mesh =
                nav == nullptr
                    ? "no mesh: ROBOT AI CLASSIC or no map"
                    : "the walkers' meshes and paths";
            return std::string("navmesh ") +
                   (session.map_robots().show_nav() ? "on" : "off") + " (" + mesh +
                   ")";
        },
        "draws the walking robots' nav meshes and paths (ROBOT AI IMPROVED)",
        {}, on_off);

    add("superuzi", "superuzi",
        [S](const CommandArgs&) {
            return in_map(S(), [](GameSession& session) {
                return super_uzi(session.weapons().inventory());
            });
        },
        "the super UZI in hand", {"cskyder"});

    add("slugs", "slugs",
        [S](const CommandArgs&) {
            return in_map(S(), [](GameSession& session) {
                return "Every ammo pool full (" +
                       std::to_string(fill_ammo(session.weapons().inventory())) +
                       " rounds added)";
            });
        },
        "fills every ammo pool", {"ammo", "ckugler"});

    add("surgery", "surgery",
        [S](const CommandArgs&) {
            return in_map(S(), [](GameSession& session) {
                session.soldier().health = campaign::Soldier::max_health;
                session.soldier().armour = 1.0f;
                return body(session.soldier());
            });
        },
        "full health and armour", {"heal", "cfalck"});

    add("health", "health [points]",
        [S](const CommandArgs& args) {
            return in_map(S(), [&args](GameSession& session) {
                if (const std::optional<float> points =
                        args.optional_float(0, 0.0f,
                                            campaign::Soldier::max_health)) {
                    session.soldier().health = *points;
                }
                return body(session.soldier());
            });
        },
        "reads or sets the health (0.." +
            std::to_string(static_cast<int>(campaign::Soldier::max_health)) +
            ")",
        {"hp"});

    add("hurt", "hurt <points>",
        [S](const CommandArgs& args) {
            return in_map(S(), [&args](GameSession& session) {
                session.soldier().hurt(args.float_value(
                    0, 0.0f, campaign::Soldier::max_health));
                return body(session.soldier());
            });
        },
        "a hit through the armour (the grunt, the red flash)");

    add("armor", "armor [0-100]",
        [S](const CommandArgs& args) {
            return in_map(S(), [&args](GameSession& session) {
                if (const std::optional<float> percent =
                        args.optional_float(0, 0.0f, 100.0f)) {
                    session.soldier().armour = *percent / 100.0f;
                }
                return body(session.soldier());
            });
        },
        "reads or sets the armour (percent)", {"armour"});

    add("weapon", "weapon <record>",
        [S](const CommandArgs& args) {
            return in_map(S(), [&args](GameSession& session) {
                Inventory& inventory = session.weapons().inventory();
                const int record =
                    args.int_value(0, 0, WeaponTable::super_uzi);
                inventory.grant(record);
                inventory.select(record);
                return "Weapon " + std::to_string(record) + ": " +
                       name_of(inventory, record);
            });
        },
        "takes and holds a weapon", {}, [](int index) {
            std::vector<std::string> records;
            if (index == 0) {
                for (int r = 0; r <= WeaponTable::super_uzi; ++r) {
                    records.push_back(std::to_string(r));
                }
            }
            return records;
        });

    add("throw", "throw [1-5]",
        [S](const CommandArgs& args) {
            return in_map(S(), [&args](GameSession& session) {
                Inventory& inventory = session.weapons().inventory();
                if (const std::optional<int> key =
                        args.optional_int(0, 1, 5)) {
                    inventory.select_thrown(
                        Inventory::throw_keys[static_cast<std::size_t>(*key - 1)]);
                }
                return "Thrown: " + name_of(inventory, inventory.thrown()) +
                       " x" + std::to_string(inventory.ammo_for(
                                    inventory.thrown()));
            });
        },
        "picks the thrown item (as F1-F5)", {"secondary"});

    add("killall", "killall",
        [S](const CommandArgs&) {
            return in_map(S(),
                          [](GameSession& session) { return kill_all(session); });
        },
        "every robot on the map dies", {"kill"});

    add("enemies", "enemies",
        [S](const CommandArgs&) {
            return in_map(S(), [](GameSession& session) {
                return enemies_text(session);
            });
        },
        "the map's robots", {"showspawns", "cfyr"});

    add("objectives", "objectives",
        [S](const CommandArgs&) {
            return objectives_text(S());
        },
        "the mission's counter", {"obj"});

    add("moon", "moon [hit | fall | reset]",
        [S](const CommandArgs& args) {
            return in_map(S(), [&args](GameSession& session) {
                return moon_text(session.moon(), args.optional_word(0));
            });
        },
        "the night moon: its hits and fall; one hit (OW!), the fall now, or "
        "back in the sky",
        {}, [](int index) {
            if (index != 0) {
                return std::vector<std::string>{};
            }
            return std::vector<std::string>{"hit", "fall", "reset"};
        });
}

}  // namespace skynet::campaign
