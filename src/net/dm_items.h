#pragma once

// The arena's items on this machine: the server's list, asked for when the
// soldier stands in DOS's grab box and taken on the server's word (step 4).

#include <map>
#include <vector>

#include "net/dm_link.h"
#include "world/dropped_sprite.h"

namespace skynet::campaign {
class GameSession;
}

namespace skynet::net {

class DmItems {
public:
    /// pickup.gd: a pickup asks the server again after half a second.
    static constexpr double ask_every = 0.5;

    /// Both must outlive it.
    DmItems(campaign::GameSession& session, DmLink& link)
        : session_(session), link_(link) {}

    DmItems(const DmItems&) = delete;
    DmItems& operator=(const DmItems&) = delete;

    /// The items lying in the arena now, as sprites on their foot.
    const std::vector<DroppedSprite>& lying();
    /// The server's list changed.
    void changed() { dirty_ = true; }

    /// pickup.gd under Net: an item whose DOS grab box (80 across, 160 up or
    /// down) holds the soldier's feet is asked for, at most every half second;
    /// the server's word takes it.
    void ask(double now);
    /// A new round: nothing asked for yet.
    void forget_asked() { asked_.clear(); }

    /// Whether the others' are heard (the arena is up).
    enum class Others { Heard, Silent };
    /// The server says `by` took `key`: this machine's taker gets the ammo and
    /// the weapon (handler 0x11d670's line and sound; health and armour are the
    /// server's and come as a health message); somebody else's is heard where
    /// it lay.
    void taken(int key, int by, Others others);

private:
    campaign::GameSession& session_;
    DmLink& link_;
    std::map<int, double> asked_;
    std::vector<DroppedSprite> lying_;
    bool dirty_ = true;
};

}  // namespace skynet::net
