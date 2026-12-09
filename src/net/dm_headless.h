#pragma once

// Port of SkyNet.Game/Net/DmHeadless.cs: a deathmatch with no window (step 1
// of docs/multiplayer.md). `--host=MAP.605` serves the arena with the host
// standing at a spawn, `--join=ip[:port]` joins one; both keep sending poses at
// 20 Hz. With `--smoke` they check the wire end to end: each sees the other's
// pose, the client hits the host, the host hits back, the client leaves, and
// both exit 0 (1 when a step did not happen before --quit-after). The host
// prints "listening on port N" first, so --port=0 (any free port) works for
// scripts.
//
// The C# static class is the process's network front end: the app's main asks
// wants(), then split() (a windowed network game gets the network options and
// the game's own) or run() (no window at all).

#include <optional>
#include <string>
#include <vector>

#include "net/dm_run_options.h"

namespace skynet::net {

class DmHeadless {
public:
    /// One tick of the run's clock (DmHeadless::TickSeconds).
    static constexpr double tick_seconds = 1.0 / 60.0;

    /// The command line asks for a network game.
    static bool wants(const std::vector<std::string>& args);

    /// A network game without the game: --smoke (tools/net-smoke) or
    /// --headless. Otherwise --host / --join start the game in its window.
    static bool headless(const std::vector<std::string>& args);

    /// The command line split for the windowed game: the network options (for
    /// parse()) and the game's own (its usual parser), --data and --offscreen
    /// in both.
    struct Split {
        std::vector<std::string> net;
        std::vector<std::string> game;
    };
    static Split split(const std::vector<std::string>& args);

    /// Parses the arguments, finds the data, runs; the process exit code.
    static int run(const std::vector<std::string>& args);

    /// The network run's options; nullopt with `error` set when the command
    /// line is wrong.
    static std::optional<DmRunOptions> parse(
        const std::vector<std::string>& args, std::string& error);
};

}  // namespace skynet::net
