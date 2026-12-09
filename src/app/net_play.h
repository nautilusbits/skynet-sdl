#pragma once

// Port of SkyNet.App/DeathmatchMode.cs's start, frame and keys: the network
// deathmatch under way, or the network demo playing (a client on its recorded
// messages).
//
//   --host / --join, START on a network screen --> start --> DmGame
//   playdemo of a network demo ---------> start_replay --> DmGame on a player

#include <chrono>
#include <memory>
#include <optional>
#include <string>

#include "net/dm_run_options.h"

namespace retroeng {
class NetDemoData;
}
namespace retroeng::commands {
class CommandRegistry;
}
namespace retroeng::platform {
class Input;
}
namespace skynet::net {
class DmGame;
class NetDemoPlayer;
}  // namespace skynet::net

namespace skynet::app {

class PlayHost;
struct DemoClock;

class NetPlay {
public:
    /// Who asked for a game: the command line, or a network screen.
    enum class From { command_line, menu };

    NetPlay(PlayHost& host, DemoClock& clock);
    ~NetPlay();

    /// The network deathmatch running (or the network demo playing); null
    /// otherwise.
    net::DmGame* game() const noexcept { return dm_.get(); }
    /// A network demo is playing.
    bool replaying() const;
    /// A client that has no arena yet.
    bool connecting() const;

    /// A network game started (--host / --join, or START on a network screen):
    /// the demos stop, the old game goes, the server or the client starts.
    /// Null, or why not. A host from the menus is in its arena at once (the
    /// menus close); a client joining from the menu waits on the join screen
    /// until the welcome brings the arena (frame).
    std::optional<std::string> start(const net::DmRunOptions& run, From from);
    /// The deathmatch's frame, under the menus too (the wire and the server's
    /// clock go on): the network demo's clock, the game's frame, a joiner's
    /// way in, and a game the server ended back to the network screen.
    void frame(float seconds);
    /// The deathmatch's keys (dm_game.gd's _unhandled_input) with the menus
    /// shut: T or ENTER opens the chat line, which then takes the typing; a
    /// network demo's PageDown / PageUp / End follow and turn the camera; on
    /// the end-of-round screen ENTER starts a new round. True when they had
    /// this frame's input.
    bool keys(retroeng::platform::Input& input);
    /// Ends the deathmatch: waits for the frames in flight first, which draw
    /// through its avatar renderer.
    void drop();
    /// The player left it: ended, whatever the server said forgotten.
    void leave();

    /// Plays a network demo (`docs/demos.md` "Network demos"): a client on its
    /// recorded messages, no server and no simulation. Null, or why not.
    std::optional<std::string> start_replay(const std::string& name,
                                            const std::string& path);
    /// The network demo playing is a timedemo: a fixed step a frame, unpaced.
    void time_replay();
    /// Records the network game under way to `path` (what the server sends
    /// this machine's player). Null, or why not.
    std::optional<std::string> start_recording(const std::string& path);
    /// Ends a network recording (written) or demo; its line, null for neither.
    std::optional<std::string> stop_demo(const std::optional<std::string>& why);

    /// The network demos' console commands: demoseek, democam, demofollow.
    void register_commands(retroeng::commands::CommandRegistry& commands);

private:
    /// The started game's hooks and commands.
    void wire();
    /// A timedemo's rate, after the demo's line.
    std::string timed_rate() const;
    /// The replay's clock at the playback's speed, held while paused or over.
    void replay_frame(net::NetDemoPlayer& replay, float seconds);
    bool replay_keys(retroeng::platform::Input& input);
    /// The chat line takes the typing (ENTER sends, Esc drops it).
    void chat_keys(retroeng::platform::Input& input);
    /// demoseek's line: the keyframe at or before `word`'s time.
    std::string seek(const std::string& word);
    /// democam's line: the camera `word` names, or the next.
    std::string turn_camera(const std::optional<std::string>& word);

    PlayHost& host_;
    DemoClock& clock_;
    // The player goes after the game that points at it.
    std::unique_ptr<net::NetDemoPlayer> replay_;
    std::unique_ptr<net::DmGame> dm_;
    std::chrono::steady_clock::time_point timed_start_{};
    int timed_frames_ = 0;
    /// Why the server ended it (the network screen's toast).
    std::optional<std::string> ended_;
};

}  // namespace skynet::app
