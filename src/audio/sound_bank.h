#pragma once

// Port of SkyNet.Game/Audio/SoundBank.cs: the game's sound effects
// (MDMDSFXS.BSA) on the mixer, by DOS sound id (SoundIds) or file name, with
// the Godot port's levels (audio.gd):
//
//   2D one-shots at 0 dB (play_2d), the ambient bed at -13 dB, looping;
//   3D one-shots at -6 dB, faded by DOS's rule below (play_3d);
//   3D loops at -10 dB, inverse-square from 300 units, stopped past
//   5000 + 500 and started again inside 5000 (play_loop_3d).
//
// The mixer's own roll-off is 1/d; update() multiplies each tracked 3D voice by
// the other 1/d every tick, so the heard level is the port's (unit / d)^2. Call
// it (or set_listener(), which calls it) once per tick. Game thread only.
//
// The dos_ methods play by SKYNET.EXE's own rules instead (v1.01): each id at
// its table volume and pitch (SoundIds::dos_volume()), 2D voices that skip or
// restart the same id (DosOverlap, FUN_0012ef06), and 3D voices at full level
// up to 120 units, falling in a straight line to silence at dos_far, half as
// loud straight behind (FUN_0012f2c0), never occluded.

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#include "retroeng/audio/mixer.h"
#include "retroeng/audio/sound.h"
#include "retroeng/audio/spatial.h"
#include "retroeng/core/math.h"
#include "audio/sound_event.h"
#include "audio/sound_mods.h"

namespace skynet::formats {
class BsaArchive;
class GameData;
}

namespace skynet::audio {

using retroeng::Vec3;
using retroeng::audio::Looping;
using retroeng::audio::Mixer;
using retroeng::audio::VoiceHandle;

class SoundBank {
public:
    static constexpr const char* archive = "MDMDSFXS.BSA";
    /// The DOS .RAW clips: unsigned 8-bit mono at this rate.
    static constexpr int raw_rate = 11025;
    static constexpr float default_2d_db = 0.0f;
    static constexpr float default_3d_db = -6.0f;
    static constexpr float ambient_db = -13.0f;
    static constexpr float loop_db = -10.0f;
    static constexpr float loop_unit_size = 300.0f;
    static constexpr float loop_max_distance = 5000.0f;
    /// A loop is stopped this far past its maximum distance (hysteresis).
    static constexpr float loop_gate_margin = 500.0f;
    /// DOS 3D (FUN_0012f2c0): full level up to here.
    static constexpr float dos_near = 120.0f;
    /// DOS 3D: 127 - (d - 120) * 0x1557 / 65536 reaches 0 here (~1643.5 units).
    static constexpr float dos_far = dos_near + 127.0f * 65536.0f / 0x1557;
    /// DOS 3D: closer than this a source is centred and never turned down for
    /// being behind.
    static constexpr float dos_centre = 60.0f;
    /// A DOS loop is stopped this far past dos_far (DOS stops it at the edge
    /// and starts it again inside; the margin only keeps it from flapping).
    static constexpr float dos_gate_margin = 60.0f;
    /// DOS mixes at most this many placed one-shots and this many loops at once
    /// (six voices per kind); the nearest win.
    static constexpr int dos_voices = 6;

    /// How a DOS 2D sound meets the same id still playing (FUN_0012ef06's
    /// flags).
    enum class DosOverlap {
        /// Plays over it (no flag).
        Always,
        /// Not played (flag 2: the landing, the pain grunts).
        Skip,
        /// The old voice stops and the sound starts again (flags 6: the
        /// footsteps).
        Restart,
    };

    /// Which rules placed robot sounds follow: DOS's (ORIGINAL) or the
    /// ENHANCED look's walls, floors, shorter reach and movement cap.
    enum class Rules { Dos, Enhanced };

    /// What a placed DOS sound is, for Rules::Enhanced.
    enum class Placed {
        /// Anything else: DOS's rules always.
        Plain,
        /// A robot's script sound: muffled by walls and floors.
        Robot,
        /// A robot's animation-frame sound (servos, steps): also shorter
        /// reach and capped.
        RobotMove,
    };

    /// ENHANCED: a robot's movement sound is silent past here (DOS: dos_far).
    static constexpr float move_reach = 900.0f;
    /// ENHANCED: robot movement sounds play at most this many at once, inside
    /// dos_voices.
    static constexpr int move_voices = 3;
    /// ENHANCED: a height gap from this up counts as another floor.
    static constexpr float storey_height = 160.0f;
    /// ENHANCED robot sound levels: a wall between on the same floor, a wall
    /// and a floor between, another floor in plain sight.
    static constexpr float wall_gain = 0.5f;
    static constexpr float floor_wall_gain = 0.18f;
    static constexpr float floor_gain = 0.7f;

    using ReadFn = std::function<std::optional<std::vector<std::uint8_t>>(
        std::string_view)>;

    /// A 3D voice the bank keeps at the inverse-square level, or a gated loop.
    struct Tracked {
        VoiceHandle voice;
        std::shared_ptr<const retroeng::audio::Sound> sound;
        std::string name;
        int id = -1;
        Vec3 position;
        float volume = 1.0f;
        float unit = 1.0f;
        float max = 1.0f;
        bool loop = false;
        /// DOS's straight-line fade and behind rule instead of the inverse
        /// square.
        bool dos = false;
        float pitch = 1.0f;
        int priority = 0;
        Placed kind = Placed::Plain;
        /// A loop the `sounds` table plays once per approach.
        bool once = false;
        /// That once-only loop has played: not again until the listener leaves.
        bool spent = false;
        /// A loop the distance gate stopped (or never started).
        bool gated = false;
        bool removed = false;
    };

    /// A looping 3D sound: move it, stop it.
    class LoopHandle {
    public:
        LoopHandle(SoundBank& bank, std::shared_ptr<Tracked> tracked)
            : bank_(&bank), tracked_(std::move(tracked)),
              pitch_(tracked_->pitch) {}

        Vec3 position() const { return tracked_->position; }
        void set_position(const Vec3& value);

        /// Its rate as a multiple of the sound's own pitch (an engine's revs).
        float rate() const { return rate_; }
        void set_rate(float value);

        /// Its voice while the gate has it playing (none when gated).
        VoiceHandle voice() const;

        /// Whether the gate has it playing (it is near enough).
        bool audible() const;

        void stop() { bank_->remove(*tracked_); }

    private:
        SoundBank* bank_;
        // Shared: the bank's removal must not leave it dangling.
        std::shared_ptr<Tracked> tracked_;
        float pitch_ = 1.0f;
        float rate_ = 1.0f;
    };

    /// Sounds read by file name through `read` (nullopt when absent), the
    /// samples and the `sounds` table of `mods` over them (null: none).
    SoundBank(Mixer& mixer, ReadFn read, SoundMods* mods = nullptr);

    /// The game's MDMDSFXS.BSA, kept open until disposed; null when the folder
    /// has none. Future Shock's lacks SkyNET's grunt2-9, drowning and wading
    /// sounds: SKYNET.EXE plays Future Shock with SkyNET's sounds, so those come
    /// from SkyNET's archive when its folder is known.
    static std::unique_ptr<SoundBank> open(Mixer& mixer,
                                           const formats::GameData& data);

    ~SoundBank();
    SoundBank(const SoundBank&) = delete;
    SoundBank& operator=(const SoundBank&) = delete;

    /// The listener's position as the bank last heard it.
    Vec3 listener_position() const { return listener_; }

    /// Called with every request (a sound-event trace for logs and tests);
    /// null: none.
    std::function<void(const SoundEvent&)> trace;

    /// The rules placed robot sounds follow (the look's; ORIGINAL keeps
    /// DOS's).
    Rules rules = Rules::Dos;
    /// Whether a wall stands between the ears and a source (ENHANCED robot
    /// sounds); null: never.
    std::function<bool(const Vec3&, const Vec3&)> occluded;

    /// The loops set up and not stopped (near or gated).
    int loop_count() const;

    static float db_to_linear(float db);

    /// A sound by file name (a mod's replacement first,
    /// SoundMods::effective), decoded once per mount; null when it is missing
    /// or unreadable.
    std::shared_ptr<const retroeng::audio::Sound> get(std::string_view name,
                                                      bool loop = false);

    /// A sound by DOS id; null for -1, a bad id or a missing file.
    std::shared_ptr<const retroeng::audio::Sound> get(int id,
                                                      bool loop = false);

    /// A .RAW (unsigned 8-bit mono, 11025 Hz) or RIFF/WAVE PCM clip as a sound.
    static std::shared_ptr<retroeng::audio::Sound> decode(
        std::string_view name, const std::vector<std::uint8_t>& bytes,
        Looping looping = Looping::Once);

    /// A RIFF/WAVE PCM file (8 or 16 bits); null for anything else.
    static std::shared_ptr<retroeng::audio::Sound> decode_wav(
        const std::uint8_t* data, std::size_t size,
        Looping looping = Looping::Once);
    static std::shared_ptr<retroeng::audio::Sound> decode_wav(
        const std::vector<std::uint8_t>& bytes,
        Looping looping = Looping::Once) {
        return decode_wav(bytes.data(), bytes.size(), looping);
    }

    /// A one-shot without a place (the player's own sounds), `volume_db` as in
    /// the port.
    VoiceHandle play_2d(int id, float volume_db = default_2d_db);
    VoiceHandle play_2d(std::string_view name,
                        float volume_db = default_2d_db);

    /// A menu's sound: on the interface bus, so it plays while the game's
    /// sounds are paused.
    VoiceHandle play_interface(std::string_view name,
                               float volume_db = default_2d_db);

    /// Holds every game sound (loops and one-shots in flight) where it is, or
    /// lets them go on; the music and the menus' sounds are not touched.
    bool paused() const;
    void set_paused(bool value);

    /// A one-shot without a place at the id's DOS volume and pitch
    /// (FUN_0012ef06).
    VoiceHandle play_dos_2d(int id,
                            DosOverlap overlap = DosOverlap::Always);

    /// A one-shot at a world position at the caller's level, faded as DOS fades
    /// every placed sound (FUN_0012f018): full to dos_near, silent at dos_far,
    /// half behind, never muffled by walls.
    VoiceHandle play_3d(int id, const Vec3& position,
                        float volume_db = default_3d_db);
    VoiceHandle play_3d(std::string_view name, const Vec3& position,
                        float volume_db = default_3d_db);

    /// A one-shot at a place by DOS's rules (FUN_0012f018): the id's volume and
    /// pitch, the straight-line fade to dos_far, half as loud behind; none past
    /// the fade. A robot's sound (`kind`) under Rules::Enhanced is also
    /// muffled (muffle); a movement one reaches move_reach and shares
    /// move_voices.
    VoiceHandle play_dos_3d(int id, const Vec3& position,
                            Placed kind = Placed::Plain);

    /// A looping sound at a place (fires, engines, 0xEE nodes): it plays while
    /// the listener is near; null for a bad id or a missing file.
    std::unique_ptr<LoopHandle> play_loop_3d(int id, const Vec3& position,
                                             float volume_db = loop_db);

    /// A looping sound at a place by DOS's rules (the 0xEE nodes and the
    /// burning sprites, handler 0x12a97a, which plays the clip again whenever
    /// it ends): it plays while the listener is inside dos_far, at the id's
    /// volume and pitch with DOS's fade; null for a bad id or a missing file.
    std::unique_ptr<LoopHandle> play_dos_loop_3d(int id, const Vec3& position);

    /// The looping ambient bed (replaces the current one; the same one keeps
    /// playing).
    void play_ambient(int id, float volume_db = ambient_db);
    void play_ambient(std::string_view name, float volume_db = ambient_db);
    void stop_ambient();

    /// Moves the ears (also the mixer's) and updates every 3D voice.
    void set_listener(const Vec3& position, const Vec3& forward,
                      const Vec3& up);

    /// Once per tick: each 3D voice's level for where the listener is, loops
    /// started and stopped by distance, ended one-shots forgotten.
    void update(const Vec3& listener);

    /// DOS's level for a source off the listener's heading (FUN_0012f2c0, on
    /// the horizontal angle): full ahead and to the sides, then down in a
    /// straight line to half straight behind; full within dos_centre.
    static float dos_behind(const Vec3& offset, const Vec3& forward);

    /// A DOS 3D voice's level at `distance` before its volume and the behind
    /// rule: 127 - (d - 120) * 0x1557 / 65536 of 127.
    static float dos_fade(float distance);

    /// Stops every 3D voice and loop and the ambient bed (a level ends).
    void stop_all();

private:
    using SoundPtr = std::shared_ptr<const retroeng::audio::Sound>;

    struct CacheEntry {
        SoundPtr once;
        SoundPtr loop;
    };

    VoiceHandle play_2d(std::string_view name, float volume_db, int id,
                        retroeng::audio::Bus bus = retroeng::audio::Bus::Effects);

    VoiceHandle play_3d(std::string_view name, const Vec3& position,
                        float volume_db, int id);
    VoiceHandle play_dos_3d(std::string_view name, const Vec3& position,
                            int id);

    std::unique_ptr<LoopHandle> start_loop(std::unique_ptr<Tracked> tracked);

    /// The distance of the dos_voices-th nearest DOS loop within its fade
    /// (farther ones are silent), or infinity when fewer are in range.
    float nearest_loops_limit(const Vec3& listener) const;

    /// The second 1/d of the inverse square (the mixer applies the first), 0
    /// past the maximum. For a DOS voice the mixer's straight line is the whole
    /// fade and this is DOS's behind rule.
    float extra_falloff(const Tracked& tracked, float distance) const;

    retroeng::audio::Emitter3D emitter(const Tracked& tracked, float distance,
                                       Looping loop) const;

    /// Whether a placed one-shot at `distance` gets a voice: under dos_voices
    /// playing, or by taking the voice of the lowest priority (the farthest of
    /// those) when that is below `priority`, or the same and farther.
    bool make_room(float distance, int priority);
    /// A robot sound's level for walls and floors between: one ray at the
    /// start (the clips are short), e.g. a T-800 behind a wall one floor down
    /// plays at floor_wall_gain.
    float muffle(const Vec3& position) const;
    /// Whether a movement sound at `distance` may play: under move_voices of
    /// them playing, or by stopping the farthest when that is farther. Other
    /// kinds always may.
    bool move_room(Placed kind, float distance);

    /// Starts a loop inside its maximum distance, stops it past the maximum
    /// plus the margin. A once-only loop that has played waits for the listener
    /// to leave.
    void gate(Tracked& tracked, float distance);

    void remove(Tracked& tracked);

    /// How `name` plays (the mods' `sounds` table; none: unchanged).
    skynet::data::SoundEventRow event(std::string_view name) const;

    /// A placed sound's audible distance: the row's range, else the game's own.
    static float reach(const skynet::data::SoundEventRow& row, float own);

    void report(const SoundEvent& event);

    Mixer* mixer_;
    ReadFn read_;
    std::unique_ptr<formats::BsaArchive> owned_;
    /// SkyNET's archive under Future Shock's (open()); null: none.
    std::unique_ptr<formats::BsaArchive> fallback_;
    SoundMods* mods_;
    /// The mods' files the cache was read through (a mount empties it).
    std::shared_ptr<retroeng::VirtualFileSystem> cache_mods_;
    std::unordered_map<std::string, CacheEntry> cache_;
    std::vector<std::shared_ptr<Tracked>> tracked_;
    std::unordered_map<int, VoiceHandle> dos_2d_;
    VoiceHandle ambient_ = VoiceHandle::none();
    std::shared_ptr<const retroeng::audio::Sound> ambient_sound_;
    std::string ambient_name_;
    Vec3 listener_;
    Vec3 forward_ = -Vec3::unit_z();
};

}  // namespace skynet::audio
