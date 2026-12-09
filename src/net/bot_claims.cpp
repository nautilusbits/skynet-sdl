#include "net/bot_claims.h"

namespace skynet::net {

bool BotClaims::take_pick() {
    if (picks_left_ <= 0) {
        return false;
    }

    picks_left_--;
    return true;
}

bool BotClaims::unreached(int kind, int key, double now) const {
    const auto found = unreached_.find({kind, key});
    return found != unreached_.end() && found->second > now;
}

void BotClaims::mark_unreached(int kind, int key, double until) {
    unreached_[{kind, key}] = until;
}

bool BotClaims::taken_by_other(int vehicle, int bot) const {
    const auto found = by_vehicle_.find(vehicle);
    return found != by_vehicle_.end() && found->second != bot;
}

void BotClaims::claim(int vehicle, int bot) {
    release(bot);
    by_vehicle_[vehicle] = bot;
}

void BotClaims::release(int bot) {
    for (auto it = by_vehicle_.begin(); it != by_vehicle_.end(); ++it) {
        if (it->second == bot) {
            by_vehicle_.erase(it);
            return;
        }
    }
}

}  // namespace skynet::net
