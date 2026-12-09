// Port of SkyNet.Game/Net/DmItemLayout.cs.

#include "net/dm_item_layout.h"

#include <algorithm>
#include <cstddef>
#include <numeric>

#include "net/dm_protocol.h"

namespace skynet::net {

std::vector<int> DmItemLayout::spot_order(int count) {
    std::vector<int> order(static_cast<std::size_t>(std::max(count, 0)));
    std::iota(order.begin(), order.end(), 0);
    for (const int at : {7, 4}) {
        if (static_cast<int>(order.size()) > at) {
            const int moved = order[static_cast<std::size_t>(at)];
            order.erase(order.begin() + at);
            order.insert(order.begin() + 1, moved);
        }
    }
    return order;
}

std::vector<std::pair<int, int>> DmItemLayout::lay(
    int spots, const std::function<int(const std::string&)>& count_of) {
    const std::vector<int> order = spot_order(spots);
    std::vector<std::pair<int, int>> placed;

    const auto place = [&](int sprite) {
        if (placed.size() >= order.size()) {
            return false;
        }
        placed.emplace_back(order[placed.size()], sprite);
        return true;
    };

    for (const DmProtocol::ItemCategory& category : DmProtocol::dos_items()) {
        const int n = count_of(std::string(category.category));
        if (n <= 0 || category.kinds.empty()) {
            continue;
        }

        const int first =
            std::min(n, static_cast<int>(category.kinds.size()));
        for (int i = 0; i < first; ++i) {
            if (!place(category.kinds[static_cast<std::size_t>(i)].sprite)) {
                return placed;
            }
        }

        const int rest = n - first;
        if (rest == 0) {
            continue;
        }

        const int step = 0x10000 / rest;
        int pick = step >> 1;
        int k = 0;
        for (int i = 0; i < rest; ++i) {
            while (pick > category.kinds[static_cast<std::size_t>(k)].weight &&
                   k < static_cast<int>(category.kinds.size()) - 1) {
                pick -= category.kinds[static_cast<std::size_t>(k)].weight;
                ++k;
            }

            if (!place(category.kinds[static_cast<std::size_t>(k)].sprite)) {
                return placed;
            }

            pick += step;
        }
    }

    return placed;
}

}  // namespace skynet::net
