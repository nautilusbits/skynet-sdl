#pragma once

// Port of SkyNet.App/AppHost.Demos.cs (docs/demos.md): the recording under
// way, or the demo playing with its clock, speed and pause; the network's
// demos go to NetPlay.

#include <chrono>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "retroeng/core/loop.h"

namespace retroeng::commands {
struct Command;
class CommandArgs;
class CommandRegistry;
}  // namespace retroeng::commands
namespace skynet::demos {
class CampaignPlayback;
class CampaignRecorder;
}  // namespace skynet::demos
namespace skynet::settings {
struct MenuSettings;
}

namespace skynet::app {

class NetPlay;
class PlayHost;
struct DemoClock;
struct Options;

class CampaignDemos {
public:
    enum class Pace { real_time, timed };

    CampaignDemos(PlayHost& host, NetPlay& net, DemoClock& clock,
                  const Options& options,
                  const settings::MenuSettings& settings);
    ~CampaignDemos();

    bool playing() const noexcept { return playback_ != nullptr; }
    bool recording() const noexcept { return recording_ != nullptr; }
    /// The demo playing stands still.
    bool holds() const noexcept;

    /// Starts recording `name`: from the game as it stands (`mission` empty; a
    /// save of it, loaded into a fresh session) or from mission `mission`'s
    /// start (on side map `side`, when given). Null, or why not.
    std::optional<std::string> start_recording(const std::string& name,
                                               std::optional<int> mission,
                                               std::optional<int> side);
    /// Records the network game under way. Null, or why not.
    std::optional<std::string> record_net(const std::string& name);
    /// Plays demo `name` (timed: one tick a frame, unpaced). Null, or why not.
    std::optional<std::string> start_playback(const std::string& name,
                                              Pace pace);
    /// Ends a recording (written to its file) and a playback. The line for the
    /// console; null when neither ran.
    std::optional<std::string> stop(const std::optional<std::string>& why);
    /// The demo that began before the loop existed (--playdemo / --timedemo at
    /// start-up) has its clock put on it.
    void loop_started();

    /// A tick of the demo playing: its events, then its input in `tick`'s
    /// place. False: it ran to its end (and was stopped).
    bool before_playback_tick(retroeng::TickInput& tick);
    void after_playback_tick();
    /// The same for the recording.
    void before_recorded_tick();
    void after_recorded_tick(const retroeng::TickInput& tick);
    /// A console command that changes the game, kept as the recording's event.
    void record_command(const retroeng::commands::Command& command,
                        const std::vector<std::string>& words);
    /// The demos' console commands: record, stop, playdemo, timedemo,
    /// demospeed, demopause.
    void register_commands(retroeng::commands::CommandRegistry& commands);

private:
    void register_recording(retroeng::commands::CommandRegistry& commands);
    void register_playback(retroeng::commands::CommandRegistry& commands);
    /// `record`'s line.
    std::string record(const retroeng::commands::CommandArgs& args);
    /// The playback's speed on the loop (several ticks a frame at the fast
    /// speeds).
    void apply_clock();
    /// The player's VSync again, after a timedemo.
    void restore_vsync();
    /// A timedemo's one tick a frame and its clock.
    void start_timing();
    /// The demo ran to its end: the result in the log and on the status line
    /// (a timedemo's frame rate).
    void finish_playback();
    /// --rehash's end: the demo written again with the checks just taken.
    /// The line for the log.
    std::string rehash();
    std::optional<std::string> stop_recording(
        const std::optional<std::string>& why);
    std::optional<std::string> stop_playback(
        const std::optional<std::string>& why);

    PlayHost& host_;
    NetPlay& net_;
    DemoClock& clock_;
    const Options& options_;
    const settings::MenuSettings& settings_;
    std::unique_ptr<demos::CampaignRecorder> recording_;
    std::unique_ptr<demos::CampaignPlayback> playback_;
    /// The playing demo's file (--rehash writes it again).
    std::string path_;
    std::chrono::steady_clock::time_point timedemo_start_{};
    /// The frames presented when the timedemo started (PlayHost's count).
    int timedemo_presented_ = 0;
};

}  // namespace skynet::app
