#pragma once

// skynet-master's whole run (tools/SkyNet.Master/Program.cs): the command
// line, master.json, the log sinks, the engine's MasterServer and its loop.
//
//   stdin --> StdinLines --> MasterConsole --+
//                                            v
//   UDP <-----------------------> MasterServer.poll() every 10 ms --> Log
//
// The log goes to stdout (and to the config's log_file). Ctrl+C or SIGTERM
// stops it. Exit codes: ExitCode.

#include <string>
#include <vector>

namespace skynet::master {

enum class ExitCode : int {
    /// Stopped (quit, a signal, --quit-after, --help).
    Stopped = 0,
    /// The port did not open.
    NoPort = 1,
    /// A bad command line or config.
    BadSetup = 2,
};

class MasterRunner {
public:
    /// Runs the master with `args` (without the program's name).
    static ExitCode run(const std::vector<std::string>& args,
                        const std::string& version);
};

}  // namespace skynet::master
