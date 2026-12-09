#pragma once

// Port of SkyNet.Game/Audio/SoundIds.cs: SKYNET.EXE's sound-id table (v1.00 VA
// 0x4ff00: 126 records of 20 bytes, field 0 a pointer to the 8.3 file name in
// MDMDSFXS.BSA). Every id-based sound in the engine indexes it: weapon records
// (fire, select, dry fire), ammo types (fire, impact), the action table's
// one-shot sound nodes (0xdb-0xec) and AI frame events. -1 means "no sound" in
// every DOS table. v1.01 keeps the table at VA 0x50100: +0 the name, +4 the
// volume (0-128), +8 the pitch (128 = the clip's 11025 Hz), +0xc a second level
// the 3D path checks, +0x10 how many voices play it now.

#include <array>
#include <cstdint>
#include <optional>
#include <string_view>

namespace skynet::audio {

class SoundIds {
public:
    static constexpr int pipe_hit = 0;
    static constexpr int jump_metal = 0x18;
    static constexpr int explosion1 = 33;
    static constexpr int wind = 87;

    /// The archive names by id.
    static const std::array<std::string_view, 126>& names();

    /// Each id's volume of 128 (v1.01 0x50100 +4): the 2D path plays it at
    /// volume x master / 128 (FUN_0012ef06), the 3D path also scales it by the
    /// distance (FUN_0012f018).
    static const std::array<std::uint8_t, 126>& dos_volume();

    /// Each id's pitch of 128 (v1.01 0x50100 +8): any other value plays the
    /// clip at 11025 x pitch / 128 Hz (the HK's hk2.raw variants, the left
    /// gravel step's 80).
    static const std::array<std::uint8_t, 126>& dos_pitch();

    /// An id's DOS volume as a gain (volume / 128); 0 for a bad id.
    static float dos_gain(int id);

    /// An id's DOS pitch as a rate multiple (pitch / 128); 1 for a bad id.
    static float dos_rate(int id);

    /// The archive file of a sound id; nullopt for -1 and ids out of range.
    static std::optional<std::string_view> name_of(int id);
};

}  // namespace skynet::audio
