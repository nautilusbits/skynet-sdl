#pragma once

// A mission's end (SKYNET.EXE v1.01 FUN_00121fe3): the counter reaching 0 lets
// the game run complete_delay more, then WELLDONE.IMG stands complete_hold;
// act 0x2B or death shows FAILED.IMG for failed_hold. What follows (the next
// mission, the restart) is the session's.

#include <optional>

namespace skynet::campaign {

/// Where the session is in its mission.
enum class SessionPhase { Playing, Complete, Failed, CampaignOver };

class MissionEnd {
public:
    /// DOS's game clock (DAT_00038c00): 70 ticks a second (FUN_00124c63 adds
    /// 0x460000 / frame rate).
    static constexpr float game_clock_hz = 70.0f;
    /// The PC's BIOS tick (0x46C), 1 193 182 / 65 536 a second: FUN_0011b80f
    /// waits on it.
    static constexpr float bios_ticks_per_second = 1193182.0f / 65536.0f;
    /// The game plays on this long after the counter reaches 0 (FUN_00121fe3
    /// stamps the clock and waits until it has run more than 0x68 ticks): the
    /// last line is read before the banner.
    static constexpr float complete_delay = 0x68 / game_clock_hz;
    /// The banner over the frozen frame (FUN_0011b80f(0xAF): 0xAF >> 2 = 43
    /// BIOS ticks, about 2.36 s), for WELL DONE and FAILED alike; then the
    /// screen goes black and the next step comes.
    static constexpr float banner_hold =
        static_cast<float>(0xAF >> 2) / bios_ticks_per_second;
    /// WELLDONE.IMG stands banner_hold, then the next mission's briefing.
    static constexpr float complete_hold = banner_hold;
    /// FAILED.IMG stands banner_hold, then RESTART MISSION?.
    static constexpr float failed_hold = banner_hold;
    /// The banner art FUN_00121fe3 loads from MDMDIMGS.BSA (MDMDHRES.BSA in the
    /// hi-res set).
    static constexpr const char* complete_image = "WELLDONE.IMG";
    static constexpr const char* failed_image = "FAILED.IMG";
    /// Death plays sound 108 (FUN_00122b52).
    static constexpr int death_sound = 108;

    /// What step() brought: the WELL DONE banner, or a banner's end.
    enum class Step { none, completed, ended };
    /// The message box's last line.
    enum class Typing { under_way, done };

    SessionPhase phase() const noexcept { return phase_; }
    bool playing() const noexcept { return phase_ == SessionPhase::Playing; }
    /// The phase's banner; null without one.
    const char* banner_image() const;

    /// Play (again), nothing ending.
    void play();
    /// The objectives are done: the delay runs, unless it does already.
    void complete(float clock);
    /// MISSION FAILED; false when not playing.
    bool fail(float clock);
    /// No mission follows.
    void end_campaign() noexcept { phase_ = SessionPhase::CampaignOver; }
    /// Ends the banner's wait; false without one.
    bool skip(float clock);

    /// The timers at `clock`.
    Step step(float clock, Typing typing);

    /// The wait left before the banner, for a save.
    std::optional<float> complete_in(float clock) const;
    /// Play with a saved wait.
    void restore(const std::optional<float>& complete_in, float clock);

private:
    SessionPhase phase_ = SessionPhase::Playing;
    std::optional<float> complete_at_;
    std::optional<float> end_at_;
};

}  // namespace skynet::campaign
