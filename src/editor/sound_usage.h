#pragma once

// Port of SkyNet.Edit/SoundUsage.cs: what plays a sample of MDMDSFXS.BSA:
// every DOS sound id naming the file, then the tables and the game code that
// play those ids.
//
//   EXPLO1.RAW -> ids [33] -> weapons (fire, select, dry) . ammo (fire, impact)
//                              . robots (engine, script, frame events)
//                              . acts 0xDB-0xEB . destruction
//                              . burning sprites . game

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "data/table_rows.h"
#include "formats/ais_data.h"

namespace skynet::editor {

/// One thing that plays a sample: its kind ("weapon", "robot", ...) and what
/// it is.
struct SoundUse {
    std::string kind;
    std::string what;

    bool operator==(const SoundUse& other) const {
        return kind == other.kind && what == other.what;
    }
};

class SoundUsage {
public:
    static constexpr std::string_view weapon = "weapon";
    static constexpr std::string_view ammo = "ammo";
    static constexpr std::string_view robot = "robot";
    static constexpr std::string_view act = "act";
    static constexpr std::string_view destruction = "destruction";
    static constexpr std::string_view sprite = "sprite";
    static constexpr std::string_view game = "game";

    /// The DOS sound ids that play `sample` ("EXPLO1.RAW"), in id order.
    static std::vector<int> ids(std::string_view sample);

    /// Everything that plays `sample`, by the shipped (and mounted mods')
    /// tables.
    static std::vector<SoundUse> uses(std::string_view sample);

    /// Everything that plays `sample` by these tables.
    static std::vector<SoundUse> uses(
        std::string_view sample,
        const std::vector<data::WeaponRow>& weapons,
        const std::vector<data::AmmoRow>& ammo,
        const formats::AisData& ais,
        const std::vector<data::DestructionRow>& destruction);
};

/// A sample's format as stored: a DOS .RAW (unsigned 8-bit mono, 11025 Hz) or
/// a RIFF/WAVE's fmt chunk.
struct SampleFormat {
    int rate = 0;
    int bits = 0;
    int channels = 0;
    int frames = 0;

    /// The length in seconds.
    double seconds() const {
        return rate > 0 ? static_cast<double>(frames) / rate : 0.0;
    }

    /// The format of `bytes` named `name`; nullopt for a WAVE it cannot read.
    static std::optional<SampleFormat> of(std::string_view name,
                                          const std::vector<std::uint8_t>& bytes);
};

}  // namespace skynet::editor
