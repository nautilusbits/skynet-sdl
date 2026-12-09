#include "gameplay/campaign/hit_flash.h"

#include <cmath>
#include <fstream>
#include <iterator>

#include "formats/game_data.h"
#include "formats/palette.h"

namespace skynet::campaign {

namespace {

// 0x280000 per second in 16.16 rows.
constexpr float rows_per_second = 40.0f;
// The last row drawn; past it the flash ends.
constexpr float last_row = static_cast<float>(HitFlash::rows - 1);
// Where the next flash starts once one ended.
constexpr float restart_row = 4.0f;

}  // namespace

std::optional<std::vector<std::uint8_t>> HitFlash::load_table(
    const formats::GameData& data) {
    std::ifstream in(std::filesystem::u8path(data.front_path(table_file)),
                     std::ios::binary);
    if (!in) {
        return std::nullopt;
    }

    std::vector<std::uint8_t> table{std::istreambuf_iterator<char>(in),
                                    std::istreambuf_iterator<char>()};
    if (table.size() != static_cast<std::size_t>(rows * formats::Palette::colors)) {
        return std::nullopt;
    }
    return table;
}

std::optional<int> HitFlash::row() const {
    if (!active_) {
        return std::nullopt;
    }
    return static_cast<int>(std::floor(level_ + 0.5f));
}

float HitFlash::strength() const {
    const std::optional<int> now = row();
    return now ? 1.0f - static_cast<float>(*now) / last_row : 0.0f;
}

void HitFlash::tick(float seconds) {
    if (!active_) {
        return;
    }

    level_ += rows_per_second * seconds;
    if (level_ <= last_row) {
        return;
    }

    level_ = restart_row;
    active_ = false;
}

void HitFlash::reset() noexcept {
    level_ = 0.0f;
    active_ = false;
}

}  // namespace skynet::campaign
