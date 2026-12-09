#pragma once

// Port of tools/SkyNet.Verify/Driver.cs, TriggerLock.cs and SkyNET.Edit/TriggerFire.cs: the
// headless behaviour driver that plays a map the way a player would, the
// Godot trigger lock's node reader and effect equivalence check, and the
// editor's "Fire trigger". No window or renderer.

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "retroeng/core/math.h"
#include "formats/map_file.h"
#include "formats/transfrm_prs.h"
#include "world/behaviour/behaviour_events.h"
#include "world/behaviour/level_behaviour.h"
#include "world/behaviour/mission_progress.h"

namespace skynet::editor {


/// One map's behaviour driven headless the way a player would, with no
/// physics: the eye placed at a record, the key down for one tick, the feet on
/// a pad, a hit. Effects come out in the Godot trigger graph's vocabulary
/// (EffectLog). Between activations the player waits far away and the movers
/// are allowed to arrive.
class Driver {
public:
    /// One fixed tick (the Godot port's 35 Hz).
    static constexpr float dt = 1.0f / 35.0f;
    /// Where the player waits between activations.
    static constexpr retroeng::Vec3 away{-1.0e7f, -1.0e7f, -1.0e7f};
    /// The longest wait for movers to arrive; a rotator never does.
    static constexpr float settle_max = 30.0f;
    /// How long a fresh map runs before a check (its start cues and lifts
    /// settle).
    static constexpr float settle_start = 2.0f;

    /// The caller keeps `map_file`, `transfrm` and `progress` alive for the
    /// driver's life. The player starts at `feet`/`eye`, or away when unset.
    Driver(const formats::MapFile& map_file,
           const formats::TransfrmPrs& transfrm,
           behaviour::MissionProgress& progress,
           std::optional<retroeng::Vec3> feet = std::nullopt,
           std::optional<retroeng::Vec3> eye = std::nullopt);

    /// A fresh map settled from its start (settle_start), its start effects
    /// drained.
    static Driver ready(const formats::MapFile& map_file,
                        const formats::TransfrmPrs& transfrm,
                        behaviour::MissionProgress& progress);

    /// A wall button: a mesh with the wall-button bit and a name, set off by
    /// the crosshair and the key.
    static bool is_wall_button(const formats::MapEntity& entity);

    const formats::MapFile& map() const { return *map_; }
    behaviour::MissionProgress& mission() { return *mission_; }
    const behaviour::MissionProgress& mission() const { return *mission_; }
    behaviour::LevelBehaviour& behaviour() { return *behaviour_; }
    const behaviour::LevelBehaviour& behaviour() const { return *behaviour_; }
    behaviour::EffectLog& log() { return *log_; }
    const behaviour::EffectLog& log() const { return *log_; }

    /// One press: a wall button by the crosshair, a gate by its own handler
    /// with the eye on it; then the movers arrive with the player away.
    std::vector<std::string> press(const formats::MapEntity& entity,
                                   const retroeng::Vec3& eye);
    /// The feet on floor pad `off` for a tick, then the movers arrive.
    std::vector<std::string> walk(int off);
    /// The feet at doorway `feet` for a tick (it arms); what that did.
    std::vector<std::string> touch(const retroeng::Vec3& feet);
    /// The key with the feet at doorway `feet` (it takes the exit), the movers
    /// arriving.
    std::vector<std::string> take_exit(const retroeng::Vec3& feet);
    /// A hit of `damage` on `off`, then the movers arrive.
    std::vector<std::string> shoot(int off, float damage);
    /// Relay `off` switched on (when off), then one objective taken; the
    /// mission's counter must stand one above the relay's word
    /// (ActRules::relay_at + 1).
    std::vector<std::string> count(int off);
    /// The chain from `off` (a path's end, or a record only a chain sets off).
    std::vector<std::string> chain(int off);

    /// Where record `off` stands; away when the map has no such record.
    retroeng::Vec3 position_of(int off) const;

    /// Ticks with the player at `feet`/`eye` until no mover runs (at least
    /// `min` seconds, at most settle_max).
    void settle(float min = 1.0f,
                std::optional<retroeng::Vec3> feet = std::nullopt,
                std::optional<retroeng::Vec3> eye = std::nullopt);

    /// Takes the effects logged so far, without the "destroyed@" lines.
    std::vector<std::string> drain();

    void tick(const behaviour::PlayerProbe& probe);

private:
    const formats::MapFile* map_ = nullptr;
    behaviour::MissionProgress* mission_ = nullptr;
    std::unique_ptr<behaviour::EffectLog> log_;
    std::unique_ptr<behaviour::LevelBehaviour> behaviour_;
};

/// One node line of the Godot port's trigger lock: what its graph says the
/// node is, how it can be set off and what its first and second activation do.
struct LockNode {
    int map = 0;
    int id = 0;
    int act = 0;
    std::vector<std::string> modes;
    int death_hp = 0;
    std::vector<std::string> first;
    std::vector<std::string> second;

    /// The mode the verifier drives first (trigger_verifier.gd primary_mode),
    /// in the row's vocabulary: use, prox, exit, shot_each, shot_death,
    /// counter, path; "" for none.
    std::string primary() const { return primary_of(modes); }

    /// `primary()` of a list of lock modes (TriggerVerifier::modes).
    static std::string primary_of(const std::vector<std::string>& lock_modes);

    bool has_walk() const;
};

/// Reads `skynet.triggers.lock` (the Godot port's tests/rules): ids lower hex,
/// act bytes upper hex, modes, first[...] and second[...] effect lists.
class TriggerLock {
public:
    static std::vector<LockNode> parse(const std::vector<std::string>& lines);
    static std::vector<LockNode> load(const std::string& path);
    static std::vector<std::string> effects(const std::string& list);
};

/// What a multiset comparison of two effect lists found.
struct EquivDiff {
    std::vector<std::string> missing;
    std::vector<std::string> extra;
};

/// The graph against the runtime by content, a multiset (trigger_equiv.gd
/// compare).
class Equiv {
public:
    /// A mover with no travel has no direction: +-0 compare equal
    /// (trigger_equiv.gd canon).
    static std::string canon(const std::string& token);

    static EquivDiff compare(const std::vector<std::string>& want,
                             const std::vector<std::string>& got);

    /// trigger_verifier.gd _why: "" when equal, else "missing ...; extra ...".
    static std::string why(const std::vector<std::string>& want,
                           const std::vector<std::string>& got);

    static std::string join(const std::string& a, const std::string& b);
};

/// What one firing of a record did: the way it was set off (the verifier's
/// mode), the effects in the trigger graph's vocabulary, and the records they
/// touched (the fired one first).
struct FireResult {
    int key = 0;
    std::string mode;
    std::vector<std::string> effects;
    std::vector<int> touched;
};

/// What a running game must still do once TriggerFire::set_off returns.
enum class LiveFire {
    /// Set off: the level's own ticks run what follows.
    Done,
    /// A doorway: the soldier must stand on it and press the use key.
    Doorway,
    /// Cannot now: the mission's counter is already below the relay's word.
    Refused,
};

/// Play > Fire trigger (editor plan step E9): a record's chain run once on a
/// fresh, headless copy of the edited map's behaviour by Driver, the way its
/// checks drive a node: the map settles from its start with the player far
/// away, then the node's primary mode sets it off and the movers arrive.
/// Nothing of the document or of a running level changes.
class TriggerFire {
public:
    /// Fires record `key` of `map_file`; nullopt when the map has no such
    /// record.
    static std::optional<FireResult> fire(const formats::MapFile& map_file,
                                          const formats::TransfrmPrs& transfrm,
                                          int key);

    /// The log's lines for a firing: the record, its mode and effects, each
    /// touched record with its act's name.
    static std::vector<std::string> describe(const formats::MapFile& map_file,
                                             const FireResult& result);

    /// Sets record `key` off on a running level by its mode(), through the
    /// level's own entry points the game's tick uses (walk_on, prox_use, hit,
    /// flip, the counter): Play > Fire trigger in the preview.
    static LiveFire set_off(behaviour::LevelBehaviour& level, int key);

    /// Would record `key`, set off by `fire_mode` (mode()), do something on
    /// the running level now: the pad still up, the switch or chain trigger
    /// enabled, the record still damageable, the counter not below the
    /// relay's word. False once spent.
    static bool armed(const behaviour::LevelBehaviour& level, int key,
                      const std::string& fire_mode);

    /// The mode the verifier drives a record by (TriggerVerifier::modes, a
    /// floor pad walked on first, else LockNode::primary_of); "chain" when
    /// only a chain sets it off.
    static std::string mode(const formats::MapEntity& entity);

private:
    /// The counter mode of set_off: the relay switched on, the counter taken
    /// down to its word.
    static LiveFire count_down(behaviour::LevelBehaviour& level, int key);
};

}  // namespace skynet::editor
