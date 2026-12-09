#include "net/bot_avoids.h"

#include <algorithm>

namespace skynet::net {

namespace {

/// Avoided avoid_stuck s x its strikes (at most max_strikes).
constexpr int max_strikes = 4;
constexpr float avoid_stuck = 30.0f;

using Times = std::map<int, double>;

double until_of(const Times& times, int key) {
    const auto found = times.find(key);
    return found != times.end() ? found->second : 0.0;
}

void extend(Times& times, int key, double until) {
    times[key] = std::max(until_of(times, key), until);
}

float strike(std::map<int, int>& strikes, int key) {
    const int count = ++strikes[key];
    return avoid_stuck * static_cast<float>(std::min(count, max_strikes));
}

}  // namespace

bool BotAvoids::item(int key, double now) const {
    return until_of(items_, key) > now;
}

bool BotAvoids::vehicle(int key, double now) const {
    return until_of(vehicles_, key) > now;
}

void BotAvoids::extend_item(int key, double until) {
    extend(items_, key, until);
}

void BotAvoids::extend_vehicle(int key, double until) {
    extend(vehicles_, key, until);
}

float BotAvoids::strike_item(int key) { return strike(item_strikes_, key); }

float BotAvoids::strike_vehicle(int key) {
    return strike(vehicle_strikes_, key);
}

}  // namespace skynet::net
