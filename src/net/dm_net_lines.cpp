#include "net/dm_net_lines.h"

#include <array>
#include <utility>

#include "gameplay/campaign/game_session.h"
#include "gameplay/hud/status_queue.h"
#include "net/dm_text.h"
#include "retroeng/core/log.h"
#include "world/missions/vehicle_mode.h"

namespace skynet::net {

using dm_text::replace_all;
using missions::VehicleMode;

namespace {

/// The STRINGS.PRS [english] texts, for data without the file.
std::string fallback(std::string_view key) {
    if (key == "NewPlayer") {
        return "#P HAS ENTERED THE GAME.";
    }
    if (key == "PlayerLeft") {
        return "#P LEFT THE GAME.";
    }
    if (key == "PlayerRestart") {
        return "#P RETURNS FROM DEATH.";
    }
    if (key == "PlayerDied1") {
        return "#K KILLS #P.";
    }
    if (key == "PlayerDied2") {
        return "#K BLOWS AWAY #P.";
    }
    if (key == "PlayerDied3") {
        return "#K PUTS #P AWAY.";
    }
    if (key == "PlayerDied4") {
        return "#K SAYS GOODBYE TO #P.";
    }
    if (key == "PlayerDied5") {
        return "#K OBLITERATES #P.";
    }
    if (key == "PlayerDied6") {
        return "#K PUTS AN END TO #P.";
    }
    if (key == "PlayerDied7") {
        return "#K TERMINATES #P.";
    }
    if (key == "PlayerDied8") {
        return "#K DOWNS #P.";
    }
    if (key == "PlayerSuicide1") {
        return "#P COMMITTED SUICIDE.";
    }
    if (key == "PlayerSuicide2") {
        return "#P DECIDES LIFE IS DULL.";
    }
    if (key == "PlayerSuicide3") {
        return "#P TAKES A WRONG STEP.";
    }
    if (key == "PlayerSuicide4") {
        return "#P GOES INTO THE GREAT BEYOND.";
    }
    if (key == "LocalDied") {
        return "#K BLOWS YOU AWAY.";
    }
    if (key == "LocalSuicide") {
        return "YOU COMMITTED SUICIDE.";
    }
    return "";
}

}  // namespace

DmNetLines::DmNetLines(const campaign::GameSession& session,
                       const DmLink& link)
    : session_(session), link_(link), rng_(std::random_device{}()) {}

std::string DmNetLines::name_of(int id) {
    const auto found = link_.players().find(id);
    if (found != link_.players().end() && !found->second.name.empty()) {
        names_[id] = found->second.name;
        return found->second.name;
    }
    const auto known = names_.find(id);
    return known != names_.end() ? known->second
                                 : "PLAYER " + std::to_string(id);
}

void DmNetLines::event(std::string_view key, int player, int killer) {
    std::string text = session_.text(key, fallback(key));
    replace_all(text, "#P", name_of(player));
    replace_all(text, "#K", name_of(killer));
    retroeng::Log::info("Net", text);
    say(text);
}

void DmNetLines::say(const std::string& text) {
    if (status) {
        status(text, hud::StatusQueue::network_colour);
    }
}

void DmNetLines::died(Death how, int victim, int killer) {
    const unsigned int roll = rng_();
    event(how == Death::Alone ? "PlayerSuicide" + std::to_string(1 + (roll & 3))
                              : "PlayerDied" + std::to_string(1 + (roll & 7)),
          victim, killer);
}

void DmNetLines::note_seats() {
    for (const DmVehicle& vehicle : link_.vehicle_list()) {
        seats_.try_emplace(vehicle.key, vehicle.driver);
    }
}

void DmNetLines::seat(const DmVehicle& vehicle, DmVehicleEvent why) {
    const auto known = seats_.find(vehicle.key);
    const bool had = known != seats_.end();
    const int was = had ? known->second : 0;
    seats_[vehicle.key] = vehicle.driver;
    if (!had || was == vehicle.driver || why == DmVehicleEvent::Returned) {
        return;
    }

    const bool jeep = vehicle.kind == VehicleMode::Jeep;
    if (was != 0 && was != link_.local_id() && status) {
        status(seat_text(jeep ? "PlayerOutJeep" : "PlayerOutHK", was),
               hud::StatusQueue::network_colour);
    }
    if (vehicle.driver != 0 && vehicle.driver != link_.local_id() && status) {
        status(seat_text(jeep ? "PlayerInJeep" : "PlayerInHK", vehicle.driver),
               hud::StatusQueue::network_colour);
    }
}

std::string DmNetLines::seat_text(std::string_view key, int id) {
    std::string fallback;
    if (key == "PlayerInJeep") {
        fallback = "#P JUMPED INTO A JEEP.";
    } else if (key == "PlayerOutJeep") {
        fallback = "#P GOT OUT OF THE JEEP.";
    } else if (key == "PlayerInHK") {
        fallback = "#P FOUND AN HK.";
    } else {
        fallback = "#P DUMPED THE HK.";
    }
    std::string text = session_.text(key, fallback);
    replace_all(text, "#P", name_of(id));
    return text;
}

}  // namespace skynet::net
