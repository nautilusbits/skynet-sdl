// skynet-master: the master server (docs/multiplayer.md "Master server"),
// the C# tools/SkyNet.Master. Lists public game servers for the join screens'
// INTERNET tab, checks each answers where it says, introduces players to
// servers behind a NAT. No SDL, window, sound or game data.

#include <string>
#include <vector>

#include "master/master_runner.h"

int main(int argc, char** argv) {
    const std::vector<std::string> args(argv + 1, argv + argc);
    return static_cast<int>(
        skynet::master::MasterRunner::run(args, SKYNET_VERSION));
}
