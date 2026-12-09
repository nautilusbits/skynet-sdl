#pragma once

// The items and vehicles a bot does not seek until a time (the server's
// clock).

#include <map>

namespace skynet::net {

class BotAvoids {
public:
    bool item(int key, double now) const;
    bool vehicle(int key, double now) const;

    void set_item(int key, double until) { items_[key] = until; }
    void set_vehicle(int key, double until) { vehicles_[key] = until; }
    /// Until `until`, or longer when it was so already.
    void extend_item(int key, double until);
    void extend_vehicle(int key, double until);

    /// One more way there that failed: out of reach for this long (s), longer
    /// each time.
    float strike_item(int key);
    float strike_vehicle(int key);

private:
    std::map<int, double> items_;
    std::map<int, double> vehicles_;
    std::map<int, int> item_strikes_;
    std::map<int, int> vehicle_strikes_;
};

}  // namespace skynet::net
