#include "gameplay/campaign/mission_grants.h"

namespace skynet::campaign {

namespace {

using Grants = std::vector<AmmoGrant>;

const Grants none{};

// SkyNET: missions 3, 4, 8 restock, 6 and 7 (the jeep, the HK) the vehicle
// rockets.
const Grants sky_net_stock{{0, 200}, {4, 200}, {6, 20}, {5, 25}, {8, 2}, {9, 1}};
const Grants sky_net_rockets{{11, 40}};

// Future Shock: a vehicle mission brings vehicle rockets, the others a restock.
const Grants shock_first{{0, 300}, {4, 350}, {1, 100}};
const Grants shock_rockets{{11, 50}};
const Grants shock_stock{{0, 300}, {4, 300}, {1, 50}, {3, 1},
                         {5, 25},  {2, 10},  {8, 1}};

Grants with(Grants grants, AmmoGrant extra) {
    grants.push_back(extra);
    return grants;
}

const std::vector<Grants>& sky_net() {
    static const std::vector<Grants> table{
        none, none, sky_net_stock, sky_net_stock,
        none, sky_net_rockets, sky_net_rockets, sky_net_stock,
    };
    return table;
}

const std::vector<Grants>& future_shock() {
    static const std::vector<Grants> table{
        shock_first,
        shock_rockets,
        {{0, 300}, {1, 50}, {5, 25}, {8, 1}, {9, 1}},
        shock_stock,
        shock_rockets,
        shock_stock,
        {{0, 300}, {4, 300}, {1, 50}, {3, 1}, {2, 10}},
        shock_rockets,
        shock_rockets,
        shock_rockets,
        with(shock_stock, {9, 2}),
        shock_stock,
        shock_stock,
        shock_rockets,
        shock_rockets,
        with(shock_stock, {9, 1}),
        none,
    };
    return table;
}

}  // namespace

const std::vector<AmmoGrant>& MissionGrants::of(formats::GameKind game,
                                                int row) {
    const std::vector<Grants>& table =
        game == formats::GameKind::FutureShock ? future_shock() : sky_net();
    if (row < 0 || row >= static_cast<int>(table.size())) {
        return none;
    }
    return table[static_cast<std::size_t>(row)];
}

}  // namespace skynet::campaign
