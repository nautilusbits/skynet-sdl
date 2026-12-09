#include "render/enhanced/effect_table.h"

#include <array>
#include <charconv>
#include <map>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>
#include <utility>

#include "retroeng/core/log.h"
#include "data/game_tables.h"
#include "data/table_schemas.h"

namespace skynet::enhanced {

using data::EffectRow;
using data::TableFile;
using retroeng::Vec3;

namespace {

/// The game's own numbers, as the effect modules write them.
constexpr std::array<int, 3> tongues{0, 3, 5};
constexpr std::array<int, 3> embers_per_fire{0, 5, 12};
constexpr float ember_life = 2.4f;
constexpr std::array<int, 3> puffs_per_source{0, 8, 16};
constexpr float smoke_life = 6.0f;
constexpr std::array<int, 3> mote_count{0, 110, 280};
constexpr std::array<int, 3> blast_fire{0, 7, 11};
constexpr float fireball_life = 0.85f;
constexpr std::array<int, 3> blast_ring{0, 8, 16};
constexpr float ring_life = 1.6f;
constexpr std::array<int, 3> blast_sparks{0, 12, 28};
constexpr float blast_spark_life = 0.9f;
constexpr std::array<int, 3> blast_smoke{0, 6, 12};
constexpr std::array<int, 3> puff_dust{0, 4, 7};
constexpr std::array<int, 3> puff_sparks{0, 4, 8};
constexpr float puff_spark_life = 0.35f;
constexpr std::array<int, 3> thrown_sparks{0, 0, 2};
constexpr float spark_time = 0.45f;

/// The number as written: 2.4f reads back as 2.4, not 2.4000000953674316.
double written(float value) {
    char text[64];
    const auto result = std::to_chars(text, text + sizeof(text), value);
    return std::stod(std::string(text, result.ptr));
}

/// The game's row: counts at OFF, LOW, HIGH (OFF is always none), its life (as
/// written), the rest as drawn (multipliers of 1).
EffectRow make_row(const char* effect, const std::array<int, 3>& counts,
                   float life) {
    EffectRow row;
    row.effect = effect;
    row.low = counts[1];
    row.high = counts[2];
    row.life = written(life);
    row.size = 1.0;
    row.speed = 1.0;
    row.rise = 1.0;
    row.spread = 1.0;
    row.gravity = 1.0;
    row.intensity = 1.0;
    row.flicker = 1.0;
    row.r = 1.0;
    row.g = 1.0;
    row.b = 1.0;
    return row;
}

struct OwnRow {
    EffectRow row;
    std::vector<std::string> reads;
};

/// Each effect's row as the game draws it, and the columns it reads.
const std::vector<OwnRow>& own_rows() {
    static const std::vector<OwnRow> rows = {
        {make_row(EffectTable::fire, tongues, 0.0f),
         {EffectTable::low, EffectTable::high, EffectTable::size,
          EffectTable::speed, EffectTable::spread, EffectTable::flicker,
          EffectTable::intensity, EffectTable::r, EffectTable::g,
          EffectTable::b}},
        {make_row(EffectTable::embers, embers_per_fire, ember_life),
         {EffectTable::low, EffectTable::high, EffectTable::life,
          EffectTable::size, EffectTable::speed, EffectTable::spread,
          EffectTable::intensity, EffectTable::r, EffectTable::g,
          EffectTable::b}},
        {make_row(EffectTable::smoke, puffs_per_source, smoke_life),
         {EffectTable::low, EffectTable::high, EffectTable::life,
          EffectTable::size, EffectTable::speed, EffectTable::rise,
          EffectTable::spread, EffectTable::intensity, EffectTable::r,
          EffectTable::g, EffectTable::b}},
        {make_row(EffectTable::motes, mote_count, 0.0f),
         {EffectTable::low, EffectTable::high, EffectTable::size,
          EffectTable::speed, EffectTable::intensity, EffectTable::r,
          EffectTable::g, EffectTable::b}},
        {make_row(EffectTable::explosion, blast_fire, fireball_life),
         {EffectTable::low, EffectTable::high, EffectTable::life,
          EffectTable::size, EffectTable::rise, EffectTable::spread,
          EffectTable::intensity, EffectTable::r, EffectTable::g,
          EffectTable::b}},
        {make_row(EffectTable::explosion_dust, blast_ring, ring_life),
         {EffectTable::low, EffectTable::high, EffectTable::life,
          EffectTable::size, EffectTable::spread, EffectTable::intensity,
          EffectTable::r, EffectTable::g, EffectTable::b}},
        {make_row(EffectTable::explosion_debris, blast_sparks,
                  blast_spark_life),
         {EffectTable::low, EffectTable::high, EffectTable::life,
          EffectTable::size, EffectTable::speed, EffectTable::gravity,
          EffectTable::intensity, EffectTable::r, EffectTable::g,
          EffectTable::b}},
        {make_row(EffectTable::explosion_smoke, blast_smoke, 0.0f),
         {EffectTable::low, EffectTable::high, EffectTable::size,
          EffectTable::speed, EffectTable::rise, EffectTable::spread,
          EffectTable::intensity, EffectTable::r, EffectTable::g,
          EffectTable::b}},
        {make_row(EffectTable::impact_dust, puff_dust, 0.0f),
         {EffectTable::low, EffectTable::high, EffectTable::size,
          EffectTable::speed, EffectTable::rise, EffectTable::intensity,
          EffectTable::r, EffectTable::g, EffectTable::b}},
        {make_row(EffectTable::impact_sparks, puff_sparks, puff_spark_life),
         {EffectTable::low, EffectTable::high, EffectTable::life,
          EffectTable::size, EffectTable::speed, EffectTable::gravity,
          EffectTable::intensity, EffectTable::r, EffectTable::g,
          EffectTable::b}},
        {make_row(EffectTable::sparks, thrown_sparks, spark_time),
         {EffectTable::low, EffectTable::high, EffectTable::life,
          EffectTable::size, EffectTable::spread, EffectTable::gravity,
          EffectTable::intensity, EffectTable::r, EffectTable::g,
          EffectTable::b}},
    };
    return rows;
}

const std::map<std::string, std::vector<std::string>>& reads_of() {
    static const std::map<std::string, std::vector<std::string>> reads = [] {
        std::map<std::string, std::vector<std::string>> map;
        for (const OwnRow& own : own_rows()) {
            map[own.row.effect] = own.reads;
        }
        return map;
    }();
    return reads;
}

}  // namespace

const std::vector<std::string>& EffectTable::names() {
    static const std::vector<std::string> list = [] {
        std::vector<std::string> names;
        for (const OwnRow& own : own_rows()) {
            names.push_back(own.row.effect);
        }
        return names;
    }();
    return list;
}

EffectTable EffectTable::defaults() {
    static const EffectTable table = [] {
        std::vector<EffectRow> rows;
        for (const OwnRow& own : own_rows()) {
            rows.push_back(own.row);
        }
        return EffectTable(std::move(rows));
    }();
    return table;
}

TableFile<std::vector<EffectRow>> EffectTable::base() {
    TableFile<std::vector<EffectRow>> file;
    file.table = data::table_names::effects;
    file.source = "mod rule";
    file.tool = "EffectTable";
    file.rows = defaults().rows_;
    return file;
}

EffectTable EffectTable::current() {
    static std::mutex gate;
    static std::shared_ptr<retroeng::VirtualFileSystem> from;
    static EffectTable value = defaults();
    static bool loaded = false;

    const std::shared_ptr<retroeng::VirtualFileSystem> mods =
        data::GameTables::mods();
    const std::lock_guard lock(gate);
    if (!loaded || mods != from) {
        value = load(mods.get());
        from = mods;
        loaded = true;
    }
    return value;
}

std::vector<EffectRow> EffectTable::rows(retroeng::VirtualFileSystem* mods) {
    return data::GameTables::layer(data::table_names::effects,
                                   data::table_schemas::effects(), base(),
                                   mods)
        .rows;
}

EffectTable EffectTable::of(retroeng::VirtualFileSystem* mods) {
    return mods == nullptr ? defaults() : EffectTable(rows(mods));
}

EffectTable EffectTable::load(retroeng::VirtualFileSystem* mods) {
    try {
        std::vector<EffectRow> loaded_rows =
            mods == nullptr ? base().rows : rows(mods);

        // Held: a range over defaults().all() would outlive the temporary.
        const EffectTable game = defaults();
        std::map<std::string, EffectRow> own;
        for (const EffectRow& row : game.all()) {
            own[key(row.effect)] = row;
        }
        int changed = 0;
        for (const EffectRow& row : loaded_rows) {
            const auto found = own.find(key(row.effect));
            if (found == own.end()) {
                ++changed;
                continue;
            }
            EffectRow named = row;
            named.effect = found->second.effect;
            if (!(found->second == named)) {
                ++changed;
            }
        }
        if (changed > 0) {
            retroeng::Log::info("Mods",
                                "Table effects: " + std::to_string(changed) +
                                    " effects draw changed");
        }

        return EffectTable(std::move(loaded_rows));
    } catch (const std::exception& error) {
        retroeng::Log::warn("Mods", std::string(error.what()) +
                                        "; effects draw as the game's");
        return defaults();
    }
}

const EffectRow& EffectTable::at(std::string_view effect) const {
    const std::string wanted = key(effect);
    for (const EffectRow& row : rows_) {
        if (key(row.effect) == wanted) {
            return row;
        }
    }
    throw std::out_of_range("No effect " + std::string(effect));
}

EffectTable EffectTable::with(EffectRow row) const {
    const std::string wanted = key(row.effect);
    if (reads_of().find(wanted) == reads_of().end()) {
        throw std::out_of_range("No effect " + row.effect);
    }

    std::vector<EffectRow> rows;
    rows.reserve(rows_.size() + 1);
    for (const EffectRow& existing : rows_) {
        if (key(existing.effect) != wanted) {
            rows.push_back(existing);
        }
    }
    rows.push_back(std::move(row));
    return EffectTable(std::move(rows));
}

const std::vector<std::string>& EffectTable::reads(std::string_view effect) {
    const auto found = reads_of().find(key(effect));
    if (found == reads_of().end()) {
        throw std::out_of_range("No effect " + std::string(effect));
    }
    return found->second;
}

int EffectTable::count(const EffectRow& row, ParticleLevel level) {
    switch (level) {
        case ParticleLevel::Low:
            return row.low;
        case ParticleLevel::High:
            return row.high;
        case ParticleLevel::Off:
            break;
    }
    return 0;
}

Vec3 EffectTable::tint(const EffectRow& row) {
    return Vec3{static_cast<float>(row.r), static_cast<float>(row.g),
                static_cast<float>(row.b)};
}

Vec3 EffectTable::light(const EffectRow& row) {
    return tint(row) * static_cast<float>(row.intensity);
}

std::string EffectTable::key(std::string_view effect) {
    std::string text(effect);
    for (char& c : text) {
        if (c >= 'A' && c <= 'Z') {
            c = static_cast<char>(c - 'A' + 'a');
        }
    }
    return text;
}

EffectTable::EffectTable(std::vector<EffectRow> rows) : rows_(std::move(rows)) {
    std::vector<EffectRow> known;
    known.reserve(rows_.size());
    for (EffectRow& row : rows_) {
        if (reads_of().find(key(row.effect)) != reads_of().end()) {
            known.push_back(std::move(row));
        }
    }
    rows_ = std::move(known);
}

}  // namespace skynet::enhanced
