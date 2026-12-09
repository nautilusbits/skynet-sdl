#pragma once

// skynet-master's console commands (stdin): status, list, quit (also stop,
// exit); anything else lists them. As tools/SkyNet.Master/Program.cs.

#include <string>
#include <string_view>
#include <vector>

#include "retroeng/net/master/master_server.h"

namespace skynet::master {

/// What the master does after a command.
enum class ConsoleAction { Continue, Stop };

struct ConsoleAnswer {
    /// Lines for the log.
    std::vector<std::string> lines;
    ConsoleAction action = ConsoleAction::Continue;
};

class MasterConsole {
public:
    /// The answer to `line` (case and spaces ignored) `now` seconds after the
    /// start.
    static ConsoleAnswer answer(const retroeng::net::master::MasterServer& master,
                                std::string_view line, double now);

private:
    static std::string status(const retroeng::net::master::MasterServer& master,
                              double now);
    static std::vector<std::string> list(
        const retroeng::net::master::MasterServer& master);
};

}  // namespace skynet::master
