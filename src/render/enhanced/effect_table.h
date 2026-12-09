#pragma once

// Port of SkyNet.Game/Enhanced/EffectTable.cs: how the enhanced look's effects
// draw (docs/modding.md#effects), the table "effects", one row per effect, a
// mod rule (no shipped file: the rows below are the game's own, a mod's rows
// replace them by name). The effects read their row each frame, so a changed
// table shows at once.
//
//   Defaults (the code's numbers) <-- tables/effects.json of each mod, by "effect"
//        |
//        v
//   EffectTable::current() --> FireFlames, Atmosphere, ImpactEffects
//   EffectTable::with(row) --> EffectPreview (the editor's unsaved row)

#include <cstddef>
#include <map>
#include <string>
#include <string_view>
#include <vector>

#include "retroeng/core/math.h"
#include "data/table_rows.h"
#include "core/options.h"

namespace retroeng {
class VirtualFileSystem;
}

namespace skynet::enhanced {

class EffectTable {
public:
    /// The effects, by name.
    static constexpr const char* fire = "fire";
    static constexpr const char* embers = "embers";
    static constexpr const char* smoke = "smoke";
    static constexpr const char* motes = "motes";
    static constexpr const char* explosion = "explosion";
    static constexpr const char* explosion_dust = "explosion_dust";
    static constexpr const char* explosion_debris = "explosion_debris";
    static constexpr const char* explosion_smoke = "explosion_smoke";
    static constexpr const char* impact_dust = "impact_dust";
    static constexpr const char* impact_sparks = "impact_sparks";
    static constexpr const char* sparks = "sparks";

    /// The columns an effect may read (reads()), as the table names them.
    static constexpr const char* low = "low";
    static constexpr const char* high = "high";
    static constexpr const char* life = "life";
    static constexpr const char* size = "size";
    static constexpr const char* speed = "speed";
    static constexpr const char* rise = "rise";
    static constexpr const char* spread = "spread";
    static constexpr const char* gravity = "gravity";
    static constexpr const char* intensity = "intensity";
    static constexpr const char* flicker = "flicker";
    static constexpr const char* r = "r";
    static constexpr const char* g = "g";
    static constexpr const char* b = "b";

    /// The effects' names, in the table's order.
    static const std::vector<std::string>& names();

    /// The game's own rows (no mod).
    static EffectTable defaults();

    /// The table a mod's rows lie over (the editor's base).
    static data::TableFile<std::vector<data::EffectRow>> base();

    /// The table of the mounted mods (GameTables::mods()), read again when they
    /// change; a file that does not read is logged and the game's rows stay.
    static EffectTable current();

    /// The rows of `mods` over base(); throws std::runtime_error for a file
    /// that does not read.
    static std::vector<data::EffectRow> rows(
        retroeng::VirtualFileSystem* mods);

    /// The table of `mods`; throws std::runtime_error as rows().
    static EffectTable of(retroeng::VirtualFileSystem* mods);

    /// Effect `effect`'s row ("fire"; any case). Throws std::out_of_range for
    /// a name not in names().
    const data::EffectRow& at(std::string_view effect) const;

    /// This table with `row` in place of its effect's (a preview of an unsaved
    /// edit). Throws std::out_of_range for a name not in names().
    EffectTable with(data::EffectRow row) const;

    /// The rows, in the table's order.
    const std::vector<data::EffectRow>& all() const { return rows_; }

    /// The columns `effect` reads (the others change nothing): "low", "size"...
    /// Throws std::out_of_range for a name not in names().
    static const std::vector<std::string>& reads(std::string_view effect);

    /// A row's particles at `level`: none at PARTICLES OFF.
    static int count(const data::EffectRow& row, ParticleLevel level);

    /// A row's colour filter (linear multipliers).
    static retroeng::Vec3 tint(const data::EffectRow& row);

    /// A row's colour filter times its intensity (an added effect's light).
    static retroeng::Vec3 light(const data::EffectRow& row);

private:
    explicit EffectTable(std::vector<data::EffectRow> rows);

    /// The table of `mods`, logged: a file that does not read falls back to
    /// the game's rows.
    static EffectTable load(retroeng::VirtualFileSystem* mods);

    /// The key of an effect's name: lower case.
    static std::string key(std::string_view effect);

    std::vector<data::EffectRow> rows_;
};

}  // namespace skynet::enhanced
