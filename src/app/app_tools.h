#pragma once

// Port of SkyNet.App/AppTools.cs: what the app runs before (or instead of) a
// window: the fatal error, the headless tools (--bake, --walk-test,
// --fire-test, --music-wav, --play-script) and the small helpers the app modes
// share. The log's sinks belong to main (the engine's Log is already a port)
// and --gen-hires / --gen-relief / --gen-materials wait for the mods they
// call (HiresTextures, MaterialGuess).

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "retroeng/core/math.h"
#include "retroeng/physics/primitives.h"
#include "retroeng/platform/display.h"
#include "gameplay/enemies/difficulty.h"
#include "gameplay/weapons/damage.h"

namespace retroeng::physics {
class CollisionWorld;
}

namespace skynet::formats {
class GameData;
class MapFile;
class Palette;
class WldTerrain;
}  // namespace skynet::formats

namespace skynet::player {
class PlayerController;
}

namespace skynet::settings {
struct MenuSettings;
}  // namespace skynet::settings

namespace skynet::weapons {
struct ShotReport;
}

namespace skynet::app {

struct Options;

/// The nearest triangle of a placed mesh the eye sees straight (AppTools'
/// NearestMesh): its owner, the point, and its name in the map.
struct NearestMesh {
    int owner = -1;
    retroeng::Vec3 point;
    std::function<std::string(const formats::MapFile&)> name;
};

class AppTools {
public:
    /// The game's tick rate.
    static constexpr int ticks_per_second = 60;

    /// The command line asks for a headless tool rather than a window
    /// (--walk-test, --fire-test, --music-wav, --play-script without a
    /// screenshot).
    static bool is_tool(const Options& options);

    /// A player's run (no frame count, no menu script): a crash may show a
    /// message box, an automated run must not stop on one.
    static bool is_interactive(const Options& options);

    /// A player sees the window and can answer a dialog: not an automated
    /// run, not a hidden window (--offscreen), where a dialog never closes.
    static bool can_ask(const Options& options);

    /// An error that stops the program before the game starts: logged, and
    /// shown to a player.
    static int fatal(const std::string& message, bool show);

    static float wrap(float degrees);

    /// The console's font pixel in canvas units: whole screen pixels, one up
    /// to 1080 lines, two to 1800...
    static float console_pixel(int height);

    /// The window of a settings file: windowed at its size, borderless over
    /// the desktop, or exclusive fullscreen in its mode (none: the desktop's).
    static retroeng::platform::DisplaySetup display_of(
        const settings::MenuSettings& settings);

    /// console-history.txt beside the settings file.
    static std::string console_history_path(const std::string& settings_path);

    /// --bake / --rebake: the map blocks of SkyNET's data and, beside it,
    /// Future Shock's, then exit.
    static int bake_all(formats::GameData& data, const std::string& mods_dir,
                        bool all);

    /// G6: --bake-irradiance MAP|all: each map's irradiance volume
    /// (IrradianceScene -> irradiance_bake) into the cache, keyed as a game
    /// load keys it (IrradianceFiles: the block the game loads); a line per
    /// map.
    static int bake_irradiance(formats::GameData& data,
                               const std::string& mods_dir,
                               const std::string& which);

    /// --gen-hires: the MODS screen's GENERATE HI-RES TEXTURES into `mods_dir`
    /// (the tool in `cache_dir`), `banks` a comma-separated list of TEXTURE
    /// banks to do alone, then exit.
    static int gen_hires(formats::GameData& data, const std::string& mods_dir,
                         const std::string& cache_dir,
                         const std::optional<std::string>& banks);

    /// --gen-relief: the relief maps of an existing hi-res mod folder, from its
    /// own PNGs, then exit.
    static int gen_relief(formats::GameData& data,
                          const std::string& mod_dir);

    /// --gen-materials: the shipped materials.json drafted from the data's
    /// colours (MaterialGuess), a line per record on the console, then exit.
    static int gen_materials(formats::GameData& data,
                             const std::string& file);

    /// --play-script without a window: the session alone, every step and map
    /// change printed.
    static int play_headless(formats::GameData& data, const std::string& path,
                             enemies::DifficultyLevel difficulty);

    /// Puts the soldier at the map's start (or at --pos, an eye position, in
    /// noclip), facing --yaw/--pitch.
    static void spawn_player(player::PlayerController& player,
                             retroeng::physics::CollisionWorld& world,
                             const formats::MapFile& map,
                             const formats::WldTerrain* wld,
                             const Options& options);

    /// --walk-test: the collision world without a window; the soldier settles,
    /// then walks forward (or towards --walk-to) for the ticks asked, his feet
    /// printed every --walk-every ticks.
    static int walk_test(formats::GameData& data, const Options& options,
                         int ticks);

    /// The map's north offset in degrees: the first marker of type 7 carries
    /// it (0 without one).
    static int north_offset(const formats::MapFile& map);

    /// The laser scope's enhanced ramp (AppHost.Scope.cs's ScopeRemap): 256
    /// RGBA colours by a pixel's average byte, each brightness's green index
    /// through `palette` (a grey palette's LaserScope::remap).
    static std::vector<std::uint8_t> scope_ramp(
        const formats::Palette& palette);

    /// One shot's report as the tools print it.
    static std::string describe(const weapons::ShotReport& report);

    /// --music-wav: the map's song straight from the synth, the first N
    /// seconds, as a WAV file.
    static int music_wav(formats::GameData& data, const Options& options,
                         const std::string& path, double seconds);

    /// --fire-test: the collision world without a window; the soldier settles,
    /// then fires the UZI five times, swings the pipe, throws a pipe bomb and
    /// fires a rocket, printing every impact and blast.
    static int fire_test(formats::GameData& data, const Options& options);

    /// The nearest triangle of a placed mesh the eye sees straight (its
    /// centroid, within 1500 units); nullopt when none.
    static std::optional<NearestMesh> nearest_mesh(
        retroeng::physics::CollisionWorld& world, const retroeng::Vec3& eye);
};

/// The soldier as a blast target (FireTest): the middle of his body; the
/// points are counted (the health and the HUD are not wired here).
class SoldierTarget final : public Damageable {
public:
    explicit SoldierTarget(const player::PlayerController& player)
        : player_(player) {}

    float taken() const noexcept { return taken_; }
    /// DOS's 1000 points less what the blasts took (no death yet).
    float health() const noexcept;
    retroeng::Vec3 centre() const override;
    float radius() const override { return 0.0f; }
    bool alive() const override { return true; }
    void take_damage(const Damage& damage) override;

private:
    const player::PlayerController& player_;
    float taken_ = 0.0f;
};

/// A target for the fire test: counts what it takes.
class TestTarget final : public Damageable {
public:
    TestTarget(std::string name, const retroeng::Vec3& centre, float radius)
        : name_(std::move(name)), centre_(centre), radius_(radius) {}

    const std::string& name() const noexcept { return name_; }
    float taken() const noexcept { return taken_; }
    int hits() const noexcept { return hits_; }
    retroeng::Vec3 centre() const override { return centre_; }
    float radius() const override { return radius_; }
    bool alive() const override { return true; }
    void take_damage(const Damage& damage) override;

private:
    std::string name_;
    retroeng::Vec3 centre_;
    float radius_ = 0.0f;
    float taken_ = 0.0f;
    int hits_ = 0;
};

}  // namespace skynet::app
