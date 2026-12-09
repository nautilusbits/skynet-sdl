#pragma once

// Port of SkyNet.Game/Audio/SoundMods.cs: the mods' say in the game's samples
// (docs/modding.md#sounds): a mod's sounds/NAME.wav replaces the DOS sample
// NAME wherever it plays, and the table `sounds` (a mod rule: no shipped file,
// the rows lie over an empty table) sets how it plays.
//
//   sounds/EXPLO1.wav         highest mod that has it -> the clip (else
//                             EXPLO1.RAW from the BSA)
//   tables/sounds.json        {"sample": "EXPLO1", "volume": 1.5, ...} ->
//                             SoundBank's mixer calls

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "retroeng/audio/sound.h"
#include "retroeng/core/virtual_file_system.h"
#include "data/table_rows.h"

namespace skynet::audio {

/// A sample as it plays: the sound (null: none reads) and where it comes from
/// ("mod-name:sounds/EXPLO1.wav", or SoundMods::dos).
struct EffectiveSample {
    std::shared_ptr<const retroeng::audio::Sound> sound;
    std::string origin;
};

class SoundMods {
public:
    /// Where a mod's replacement samples lie.
    static constexpr const char* folder = "sounds/";
    /// The only format read (RIFF/WAVE PCM, 8 or 16 bits, mono or stereo, any
    /// rate).
    static constexpr const char* extension = ".wav";
    /// The origin of a sample read from the game's own archive.
    static constexpr const char* dos = "MDMDSFXS.BSA";

    using FilesFn = std::function<std::shared_ptr<retroeng::VirtualFileSystem>()>;
    using TablesFn = std::function<std::shared_ptr<retroeng::VirtualFileSystem>()>;

    /// The mounted mods (ModContent::files(), GameTables::mods()).
    static SoundMods& mounted();

    SoundMods(FilesFn files, TablesFn tables);

    /// The mods whose folder replaces samples now.
    std::shared_ptr<retroeng::VirtualFileSystem> files() const;

    /// The empty table a mod's rows lie over (the editor's base).
    static skynet::data::TableFile<std::vector<skynet::data::SoundEventRow>>
    base();

    /// The rows of `mods` over base(); throws std::runtime_error for a file
    /// that does not read.
    static std::vector<skynet::data::SoundEventRow> rows(
        retroeng::VirtualFileSystem* mods);

    /// A sample's replacement path in a mod: "explo1.raw" -> "sounds/EXPLO1.wav".
    static std::string path_of(std::string_view sample);

    /// The sample `sample` (a DOS name, "EXPLO1.RAW") as the game plays it: the
    /// highest mod's path_of() in `mods`, else `dos`'s file. A replacement that
    /// is not PCM WAV is logged and the DOS sample stays.
    static EffectiveSample effective(
        retroeng::VirtualFileSystem* mods, std::string_view sample,
        const std::function<std::optional<std::vector<std::uint8_t>>(
            std::string_view)>& dos_reader);

    /// How `sample` plays: its row, or one that changes nothing. Read again
    /// when the mods' tables change; a table that does not read is logged and
    /// ignored.
    skynet::data::SoundEventRow event(std::string_view sample);

private:
    struct Loaded {
        retroeng::VirtualFileSystem* tables = nullptr;
        std::unordered_map<std::string, skynet::data::SoundEventRow> rows;
    };

    const std::unordered_map<std::string, skynet::data::SoundEventRow>&
    current();

    static std::unordered_map<std::string, skynet::data::SoundEventRow> load(
        retroeng::VirtualFileSystem* mods);

    FilesFn files_;
    TablesFn tables_;
    std::optional<Loaded> loaded_;
};

}  // namespace skynet::audio
