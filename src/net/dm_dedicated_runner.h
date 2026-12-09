#pragma once

// Port of SkyNet.Game/Net/DmDedicatedRunner.cs: `SkyNet --dedicated --config
// server.json`, a dedicated server with no window, no GPU and no sound (SDL is
// never loaded: this path touches no SDL type, and the log says so at the start
// and the end), for a VPS or a Linux box. The log goes to stdout and to the
// config's log_file; console commands come on stdin (DmDedicated::execute).
// Ctrl+C or SIGTERM stops it cleanly. Options: --data DIR, --port N /
// --bind IP (over the config's), --quit-after S, --smoke (tools/net-smoke: exit
// 0 once two players joined, the map rotated and everybody left).
// --password-hash TEXT prints a password_sha256 for the config and exits.
//
// The C# class was the process's front end; here it is a function the app's
// main calls with its arguments (the program's name left out).

#include <string>
#include <vector>

namespace skynet::net {

class DmDedicatedRunner {
public:
    /// One tick of the server's clock (DmHeadless::TickSeconds).
    static constexpr double tick_seconds = 1.0 / 60.0;

    /// `--dedicated` or `--password-hash*` selects this path.
    static bool wants(const std::vector<std::string>& args);

    /// Serves until told to stop; the process's exit code. `base_dir` is the
    /// program's folder (AppContext.BaseDirectory; empty: the current one).
    static int run(const std::vector<std::string>& args,
                   const std::string& base_dir = {});

    /// Whether SDL's native library is in this process (it must not be).
    static std::string sdl_state();
};

}  // namespace skynet::net
