#pragma once

// What the server's bots share (DmBots.cs's BotClaims).

#include <cstdint>
#include <limits>
#include <map>
#include <optional>
#include <unordered_set>
#include <utility>

namespace skynet::net {

/// Which bot is on its way to which vehicle (one bot a vehicle, so they do not
/// all rush the same jeep), the goals found cut off, the mesh the spawns reach
/// and the tick's goal picks.
class BotClaims {
public:
    /// No cap on a tick's picks (a brain on its own).
    static constexpr int unlimited_picks = std::numeric_limits<int>::max();

    /// `picks_per_tick`: picks a tick for all bots together (DmBots).
    explicit BotClaims(int picks_per_tick = unlimited_picks)
        : picks_per_tick_(picks_per_tick) {}

    /// The polygons reachable from the arena's spawns (NavQuery::flood);
    /// none: unknown.
    std::optional<std::unordered_set<std::uint64_t>> reach;

    /// A new tick: its picks are free again.
    void new_tick() { picks_left_ = picks_per_tick_; }

    /// One of the tick's picks; false when they are spent.
    bool take_pick();

    /// Goal `key` of `kind` was found cut off lately (before `now`'s end).
    bool unreached(int kind, int key, double now) const;

    /// A search found goal `key` cut off: skipped by all bots until `until`.
    void mark_unreached(int kind, int key, double until);

    /// Somebody but `bot` is on the way to `vehicle`.
    bool taken_by_other(int vehicle, int bot) const;

    /// `bot` heads for `vehicle` (and for nothing else).
    void claim(int vehicle, int bot);

    /// `bot` heads for no vehicle.
    void release(int bot);

private:
    int picks_per_tick_;
    int picks_left_ = unlimited_picks;
    std::map<int, int> by_vehicle_;
    /// Goals (kind, key) a bot's path search found cut off, until when: the
    /// other bots skip the search (a failed one floods the mesh).
    std::map<std::pair<int, int>, double> unreached_;
};

}  // namespace skynet::net
