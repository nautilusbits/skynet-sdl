#pragma once

// Port of SkyNet.Game/Behaviour/BehaviourEvents.cs: what the level behaviour
// does that someone else presents (sounds by id, messages by index, mission
// progress, map exits, moving and breaking geometry), the listener interface
// with an empty default for every method, and EffectLog, which records the
// events in the Godot trigger graph's vocabulary for tests and logs.

#include <string>
#include <vector>

#include "retroeng/core/math.h"
#include "world/behaviour/act_rules.h"

namespace skynet::behaviour {

/// An 0xF0 doorway taken: the map to load (0 = back to the previous map) and
/// the marker set the player is placed at. The map switch itself is the
/// caller's.
struct ExitRequest {
    int source = 0;
    int target_map = 0;
    int marker_set = 0;

    bool back() const { return target_map == 0; }
};

/// A record's hit points ran out (or a chain broke it): the blast, the sound
/// and the drop of destruction type destroy_type (table 0x423d6) belong to the
/// caller.
struct DestroyEvent {
    int source = 0;
    retroeng::Vec3 position;
    int destroy_type = 0;
    int destroy_param = 0;
    bool removed = false;
};

class BehaviourListener {
public:
    virtual ~BehaviourListener() = default;

    /// A one-shot cue (0xDB-0xEB): sound id `sound_id` of the 0x4ff00 table.
    virtual void sound(int source, int sound_id, const retroeng::Vec3& at) {
        (void)source;
        (void)sound_id;
        (void)at;
    }
    /// A VOICE.PRS line (0xED).
    virtual void voice(int source, int voice_id, const retroeng::Vec3& at) {
        (void)source;
        (void)voice_id;
        (void)at;
    }
    /// An ambient loop (0xEE) starts / stops.
    virtual void loop_start(int source, int sound_id,
                            const retroeng::Vec3& at) {
        (void)source;
        (void)sound_id;
        (void)at;
    }
    virtual void loop_stop(int source) { (void)source; }
    /// A hint [Gindex+1] (0x1C-0x25) to show in the message box.
    virtual void hint(int source, int index, const std::string& text) {
        (void)source;
        (void)index;
        (void)text;
    }
    /// An objective [Mindex+1] fired (0x26-0x2A): the counter went down to
    /// `left`; DOS plays sound 0x51 and prints `text` when it is longer than 2.
    virtual void objective(int source, int index, int left,
                           const std::string& text) {
        (void)source;
        (void)index;
        (void)left;
        (void)text;
    }
    /// The objective counter reached 0: the mission is won.
    virtual void mission_complete() {}
    /// Act 0x2B: the mission is lost at once.
    virtual void mission_failed(int source) { (void)source; }
    virtual void exit(const ExitRequest& request) { (void)request; }
    /// A mover sets off: `travel` units (or 11-bit angle units) along its
    /// axis, at `speed` per second (0 = instant).
    virtual void mover_start(int source, MoverFamily family, int axis,
                             float travel, float speed) {
        (void)source;
        (void)family;
        (void)axis;
        (void)travel;
        (void)speed;
    }
    virtual void mover_stop(int source) { (void)source; }
    /// A continuous rotator starts turning.
    virtual void spin(int source) { (void)source; }
    /// A TRANSFRM.PRS wreck shows stage `stage` of `stages`.
    virtual void stage(int source, int stage, int stages) {
        (void)source;
        (void)stage;
        (void)stages;
    }
    virtual void destroyed(const DestroyEvent& e) { (void)e; }
    /// Act 0x1B: the record is killed through the normal destruction path.
    virtual void demolish(int source, float hp) {
        (void)source;
        (void)hp;
    }
    /// A variant-2 light changed: on/off and its intensity; `announce` on the
    /// first step of a run (a flicker steps every 1/20 s while its bit is up).
    virtual void light(int source, const std::string& op, bool on,
                       int intensity, bool announce) {
        (void)source;
        (void)op;
        (void)on;
        (void)intensity;
        (void)announce;
    }
    /// Water acts 0xD6-0xDA: the surface goes to `target` (level Y), absolute
    /// or as a delta.
    virtual void water(int source, float target, bool absolute) {
        (void)source;
        (void)target;
        (void)absolute;
    }
    /// 0xF3: the robot built hidden at this sprite comes out.
    virtual void spawn(int source, int param) {
        (void)source;
        (void)param;
    }
    /// A chain reached a path vehicle's head marker: the vehicle drives.
    virtual void path_start(int source) { (void)source; }
    /// A path vehicle (its actor marker) ran its path out and fired the record
    /// at its end.
    virtual void path_end(int source) { (void)source; }
    /// A walk-on pad was stood on.
    virtual void pad(int source) { (void)source; }
};

/// A listener that writes what happens in the Godot trigger graph's
/// vocabulary (snd40, exit214/0, obj0, move@078f7:slideX-128, ...), for tests
/// and logs. Optionally forwards to another listener.
class EffectLog : public BehaviourListener {
public:
    explicit EffectLog(BehaviourListener* next = nullptr) : next_(next) {}

    std::vector<std::string> effects;

    /// Takes what was logged so far.
    std::vector<std::string> drain();

    void sound(int source, int sound_id, const retroeng::Vec3& at) override;
    void voice(int source, int voice_id, const retroeng::Vec3& at) override;
    void loop_start(int source, int sound_id,
                    const retroeng::Vec3& at) override;
    void loop_stop(int source) override;
    void hint(int source, int index, const std::string& text) override;
    void objective(int source, int index, int left,
                   const std::string& text) override;
    void mission_complete() override;
    void mission_failed(int source) override;
    void exit(const ExitRequest& request) override;
    void mover_start(int source, MoverFamily family, int axis, float travel,
                     float speed) override;
    void mover_stop(int source) override;
    void spin(int source) override;
    void stage(int source, int stage, int stages) override;
    void destroyed(const DestroyEvent& e) override;
    void demolish(int source, float hp) override;
    void light(int source, const std::string& op, bool on, int intensity,
               bool announce) override;
    void water(int source, float target, bool absolute) override;
    void spawn(int source, int param) override;
    void path_start(int source) override;
    void path_end(int source) override;
    void pad(int source) override;

private:
    BehaviourListener* next_ = nullptr;
    static std::string hex(int offset);
};

}  // namespace skynet::behaviour
