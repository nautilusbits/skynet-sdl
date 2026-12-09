// Port of SkyNet.Game/Campaign/DestructionTable.cs.

#include "gameplay/campaign/destruction_table.h"

#include <memory>
#include <utility>
#include <vector>

#include "data/game_tables.h"

namespace skynet::campaign {

const DestructionTable& DestructionTable::empty() {
    static const DestructionTable table({}, {});
    return table;
}

bool DestructionTable::listed(int destroy_type) const {
    return destroy_type > 0 && destroy_type < static_cast<int>(blasts_.size());
}

int DestructionTable::spread_of(int destroy_type) const {
    if (destroy_type < 0 || destroy_type >= static_cast<int>(spreads_.size())) {
        return 0;
    }
    return spreads_[static_cast<std::size_t>(destroy_type)];
}

DestructionTable::Blast DestructionTable::blast_of(int destroy_type) const {
    if (listed(destroy_type)) {
        return blasts_[static_cast<std::size_t>(destroy_type)];
    }
    return Blast{{type_zero_effect}, -2};
}

int DestructionTable::drop_list_of(int destroy_type) const {
    if (destroy_type >= 0 &&
        destroy_type < static_cast<int>(drop_list_.size())) {
        return drop_list_[static_cast<std::size_t>(destroy_type)];
    }
    return -1;
}

int DestructionTable::pick_drop(int destroy_type,
                                retroeng::SimRandom& random) const {
    const int list = drop_list_of(destroy_type);
    if (list < 0 || list >= static_cast<int>(drops_.size()) ||
        drops_[static_cast<std::size_t>(list)].empty()) {
        return -1;
    }

    const std::vector<int>& choices = drops_[static_cast<std::size_t>(list)];
    const int sprite = choices[static_cast<std::size_t>(
        random.next(static_cast<int>(choices.size())))];
    return sprite > 0 ? sprite : -1;
}

DestructionTable DestructionTable::load() {
    std::vector<int> drop_list;
    std::vector<Blast> blasts;
    std::vector<int> spreads;
    for (const data::DestructionRow& row : *data::GameTables::destruction()) {
        drop_list.push_back(row.drop_list);
        blasts.push_back(Blast{row.effects, row.sound});
        spreads.push_back(row.spread);
    }

    std::vector<std::vector<int>> drops;
    for (const data::DropListRow& row : *data::GameTables::drop_lists()) {
        drops.push_back(row.sprites);
    }

    return DestructionTable(std::move(drop_list), std::move(drops),
                            std::move(blasts), std::move(spreads));
}

}  // namespace skynet::campaign
