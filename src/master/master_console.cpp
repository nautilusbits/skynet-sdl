#include "master/master_console.h"

#include <cctype>
#include <cstdio>
#include <utility>

namespace skynet::master {

namespace {

using retroeng::net::master::MasterListing;
using retroeng::net::master::MasterServer;

constexpr int seconds_per_minute = 60;
constexpr int seconds_per_hour = 3600;
constexpr int hours_per_day = 24;

std::string lower_trimmed(std::string_view text) {
    std::size_t first = 0;
    std::size_t last = text.size();
    while (first < last &&
           std::isspace(static_cast<unsigned char>(text[first]))) {
        ++first;
    }
    while (last > first &&
           std::isspace(static_cast<unsigned char>(text[last - 1]))) {
        --last;
    }

    std::string out(text.substr(first, last - first));
    for (char& c : out) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return out;
}

/// C#'s TimeSpan "hh:mm:ss" (the hours of the day, as the C# master printed).
std::string clock_text(double seconds) {
    const long long whole = seconds > 0.0 ? static_cast<long long>(seconds) : 0;
    char text[16];
    std::snprintf(text, sizeof text, "%02d:%02d:%02d",
                  static_cast<int>(whole / seconds_per_hour % hours_per_day),
                  static_cast<int>(whole / seconds_per_minute % seconds_per_minute),
                  static_cast<int>(whole % seconds_per_minute));
    return text;
}

/// skynet/9 1.2.3.4:27015 direct 'NAME' MAP.605 3/8 +1 bots password
std::string row(const MasterListing& s) {
    return s.info.game_id + "/" + std::to_string(s.info.protocol) + " " +
           s.address.text() + " " + (s.nat() ? "NAT" : "direct") + " '" +
           s.info.name + "' " + s.info.map + " " +
           std::to_string(s.info.players) + "/" +
           std::to_string(s.info.max_players) + " +" +
           std::to_string(s.info.bots) + " bots" +
           (s.info.password ? " password" : "");
}

}  // namespace

ConsoleAnswer MasterConsole::answer(const MasterServer& master,
                                    std::string_view line, double now) {
    ConsoleAnswer answer;
    const std::string command = lower_trimmed(line);
    if (command.empty()) {
        return answer;
    }
    if (command == "status") {
        answer.lines.push_back(status(master, now));
        return answer;
    }
    if (command == "list") {
        answer.lines = list(master);
        return answer;
    }
    if (command == "quit" || command == "stop" || command == "exit") {
        answer.action = ConsoleAction::Stop;
        return answer;
    }

    answer.lines.push_back("commands: status, list, quit");
    return answer;
}

std::string MasterConsole::status(const MasterServer& master, double now) {
    return std::to_string(master.listed()) + " listed, " +
           std::to_string(master.pending()) + " being checked, " +
           std::to_string(master.pages_sent()) + " pages sent, " +
           std::to_string(master.introductions()) + " introductions, " +
           std::to_string(master.rate_limited()) + " rate-limited, up " +
           clock_text(now);
}

std::vector<std::string> MasterConsole::list(const MasterServer& master) {
    std::vector<std::string> lines;
    for (const auto& [game, protocol] : master.games()) {
        for (const MasterListing& s : master.listings(game, protocol)) {
            lines.push_back(row(s));
        }
    }
    return lines;
}

}  // namespace skynet::master
