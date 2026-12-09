#pragma once

// Port of SkyNet.Game/Demos/CampaignDemo.cs: SkyNET's demos on the engine's
// DemoData (docs/demos.md): what the header holds, how a fresh session is put
// where the recording began, and the events between ticks (console commands
// that change the game, RESTART MISSION, a DIFFICULTY change).
//
//   record:   fresh session -> start(mission | save) -> each tick: input ->
//             session -> hashes -> file
//   playback: fresh session -> begin(demo) -> each tick: events, recorded input
//             -> session -> compare

#include <cstdint>
#include <functional>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "retroeng/core/demo_file.h"
#include "retroeng/core/loop.h"
#include "gameplay/campaign/full_pickups.h"

namespace retroeng::commands {
class CommandRegistry;
struct Command;
}  // namespace retroeng::commands

namespace skynet::formats {
class GameData;
enum class GameKind;
}  // namespace skynet::formats

namespace skynet::campaign {
class CampaignControls;
class GameSession;
struct SaveGame;
}  // namespace skynet::campaign

namespace skynet::enemies {
enum class DifficultyLevel;
enum class RobotAi;
}  // namespace skynet::enemies

namespace skynet::demos {

/// How a demo's run starts: a mission from its first map (or a side map), or
/// a save.
enum class DemoStartKind { Mission, Save };

class CampaignDemo {
public:
    static constexpr const char* extension = ".sndemo";
    /// The folder beside the game the demos go in.
    static constexpr const char* folder_name = "demos";

    /// Header keys.
    static constexpr const char* key_game = "game";
    static constexpr const char* key_build = "build";
    static constexpr const char* key_data = "data";
    static constexpr const char* key_start = "start";
    static constexpr const char* key_mission = "mission";
    static constexpr const char* key_map = "map";
    static constexpr const char* key_difficulty = "difficulty";
    static constexpr const char* key_seed = "seed";
    static constexpr const char* key_mods = "mods";
    static constexpr const char* key_blocks = "blocks";
    static constexpr const char* key_tick_rate = "tick rate";
    static constexpr const char* key_recorded = "recorded";
    static constexpr const char* key_robot_ai = "robot ai";
    static constexpr const char* key_full_pickups = "full pickups";

    /// The event that restarts the mission (RESTART MISSION chosen on the
    /// box).
    static constexpr const char* restart_event = "!restart";
    /// The event that changes DIFFICULTY ("!difficulty High").
    static constexpr const char* difficulty_event = "!difficulty";
    /// The event that changes ROBOT AI ("!robotai Improved").
    static constexpr const char* robot_ai_event = "!robotai";
    /// The event that changes FULL PICKUPS ("!fullpickups Leave").
    static constexpr const char* full_pickups_event = "!fullpickups";

    /// The demos folder beside the game.
    static std::string default_folder();

    /// The file of demo `name`: a path as given, else
    /// `demos/<name>.sndemo` (`folder` overrides default_folder()).
    static std::string path_of(const std::string& name,
                               std::optional<std::string> folder = std::nullopt);

    /// Keeps the file at `path` as `path`.old (.old2, .old3... when taken)
    /// before a rehash writes over it; the name it got.
    static std::string keep_old(const std::string& path);

    /// This build (the version the C# assembly was stamped with).
    static const std::string& build();

    /// The session commands a recording keeps (the rest only read the game).
    /// Names are lower case.
    static const std::set<std::string>& recorded_commands();

    /// A new demo of `session` about to start: the header but the start.
    static retroeng::DemoData create(campaign::GameSession& session,
                                     const campaign::CampaignControls& controls,
                                     enemies::DifficultyLevel difficulty,
                                     const std::string& mods_directory,
                                     bool baked);

    /// The start: mission `mission` (on `map`, a side map of it, when given)
    /// with the kit the soldier carries now and the generator's state now.
    static void set_mission_start(retroeng::DemoData& demo,
                                  campaign::GameSession& session, int mission,
                                  std::optional<int> map);

    /// The start: `save` (its generator state included).
    static void set_save_start(retroeng::DemoData& demo,
                               const campaign::SaveGame& save);

    static DemoStartKind start_kind(const retroeng::DemoData& demo);

    static enemies::DifficultyLevel difficulty_of(
        const retroeng::DemoData& demo);

    /// The ROBOT AI the demo was recorded with; a demo from before the
    /// setting: Classic.
    static enemies::RobotAi robot_ai_of(const retroeng::DemoData& demo);

    /// The FULL PICKUPS the demo was recorded with; a demo from before the
    /// setting: TAKE.
    static campaign::FullPickups full_pickups_of(
        const retroeng::DemoData& demo);

    /// Why `demo` cannot be played on `data` (nullopt: it can), and the
    /// warnings that may explain a desync (another build, other data, other
    /// mods).
    static std::optional<std::string> refusal(
        const retroeng::DemoData& demo, const formats::GameData& data,
        const std::string& mods_directory, bool baked,
        std::vector<std::string>& warnings);

    /// Puts a fresh `session` where the recording began: DIFFICULTY, then the
    /// save loaded, or the kit and the generator set and the mission started.
    static void begin(campaign::GameSession& session,
                      const retroeng::DemoData& demo);

    /// Applies an event before its tick: RESTART MISSION, a DIFFICULTY change,
    /// or a console command run through `commands`.
    static void apply(campaign::GameSession& session, const std::string& text,
                      retroeng::commands::CommandRegistry& commands);

    /// A command's words as one line that parses back to them.
    static std::string line(const std::vector<std::string>& words);

    /// The data folder's files by name and size (cheap; a different set of
    /// archives shows).
    static std::string data_fingerprint(const formats::GameData& data);

    /// The mods the tables come from, each with a hash: a folder's tables,
    /// maps and missions by content and its other files by size; a ZIP by its
    /// size.
    static std::string mods_field(const std::string& mods_directory,
                                  const std::vector<std::string>& mods);

    /// One mod's hash: eight hex digits, `missing`, or `?`.
    static std::string mod_hash(const std::string& mods_directory,
                                const std::string& name);

    /// The game's name as the C# GameKind prints it.
    static std::string game_name(formats::GameKind game);
};

/// A recording under way: the tick's input and hashes after each tick, the
/// events between.
class CampaignRecorder {
public:
    CampaignRecorder(retroeng::DemoData demo, std::string path);

    CampaignRecorder(const CampaignRecorder&) = delete;
    CampaignRecorder& operator=(const CampaignRecorder&) = delete;

    retroeng::DemoData& demo() { return demo_; }
    const retroeng::DemoData& demo() const { return demo_; }
    const std::string& path() const { return path_; }
    int ticks() const { return recorder_.tick(); }

    /// Before a tick: a DIFFICULTY, a ROBOT AI or a FULL PICKUPS changed since
    /// the last one is kept as an event.
    void before_tick(enemies::DifficultyLevel difficulty,
                     enemies::RobotAi robot_ai,
                     campaign::FullPickups full_pickups);

    /// After a tick that ran with `input`.
    void after_tick(campaign::GameSession& session,
                    const retroeng::TickInput& input);

    /// A console command ran: kept when it changes the game.
    void command(const retroeng::commands::Command& command,
                 const std::vector<std::string>& words);

    /// RESTART MISSION was chosen.
    void restart();

    /// Writes the demo (its folder made); the file's path.
    const std::string& save();

private:
    retroeng::DemoData demo_;
    retroeng::DemoRecorder recorder_;
    std::string path_;
    enemies::DifficultyLevel difficulty_;
    enemies::RobotAi robot_ai_;
    campaign::FullPickups full_pickups_;
};

/// Whether a playback compares the session's hashes after each tick (Off:
/// --benchmark, no SessionHash per tick and no desync found; Rehash:
/// --rehash, each tick's hashes kept for rehashed() instead of compared).
enum class DemoChecks { Each, Off, Rehash };

/// A demo played back on a session: before each tick the due events and the
/// recorded input, after it the hashes compared.
class CampaignPlayback {
public:
    CampaignPlayback(retroeng::DemoData demo,
                     const campaign::CampaignControls& controls,
                     DemoChecks checks = DemoChecks::Each);

    DemoChecks checks() const { return checks_; }

    retroeng::DemoCursor& cursor() { return cursor_; }
    const retroeng::DemoCursor& cursor() const { return cursor_; }
    const retroeng::DemoData& demo() const { return demo_; }
    bool done() const { return cursor_.done(); }
    /// The first desync found (null while in step).
    const retroeng::DemoDesync* desync() const {
        return cursor_.desync ? &*cursor_.desync : nullptr;
    }

    /// One tick: the events due (through `apply`), the recorded input (the
    /// caller's own work around the tick, then after_tick()).
    retroeng::TickInput before_tick(
        const std::function<void(const std::string&)>& apply);

    /// After the tick: the hashes compared. The first desync, when this tick
    /// found it.
    const retroeng::DemoDesync* after_tick(campaign::GameSession& session);

    /// One whole tick on `session` through `controls`.
    const retroeng::DemoDesync* step(
        campaign::GameSession& session,
        const std::function<void(const std::string&)>& apply);

    /// A Rehash playback played to its end: the demo with its recorded
    /// header, start, inputs and events and the checks taken now (after an
    /// intended change to the game, the old checks report a desync).
    retroeng::DemoData rehashed() const;

private:
    const campaign::CampaignControls* controls_ = nullptr;
    retroeng::DemoData demo_;
    std::vector<std::string> names_;
    retroeng::DemoCursor cursor_;
    DemoChecks checks_ = DemoChecks::Each;
    /// Rehash: the checks taken so far, as DemoData keeps them.
    std::vector<std::uint32_t> hashes_;
    std::vector<float> probes_;
};

}  // namespace skynet::demos
