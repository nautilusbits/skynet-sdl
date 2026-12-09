#pragma once

// Port of SkyNet.Game/Net/DmAvatarTable.cs: DOS's thirteen deathmatch avatars
// (SKYNET.EXE v1.01 table 0x312bf + n*0x6d, file offset 0x84dd0): +0 the
// skin's texture bank, +4.. the body, head, head-shot, idle body and idle
// head models; native_skin is the bank the models are textured from in the
// files, which the skin replaces.

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "net/dm_protocol.h"

namespace skynet::net {

struct DmAvatarLook {
    int number = 1;
    int skin = 0;
    std::string body;
    std::string head;
    std::string idle_body;
    std::string idle_head;
    int native_skin = 0;

    /// Avatars 7 and 13 are machines (0x134a39): the TERMINATOR class.
    bool machine() const;
    DmClass cls() const { return machine() ? DmClass::Terminator : DmClass::Human; }

    /// The skin as a bank remap for the model surfaces (none for the files'
    /// own): {from, to}.
    std::optional<std::pair<int, int>> skin_remap() const;

    /// "SOLDIER 2", "TERMINATOR 4", "WOMAN 1": the kind and which of its
    /// skins.
    std::string name() const;

    /// The kind: SOLDIER (1-3), TERMINATOR (4-7), WOMAN (8-13).
    std::string kind() const;
};

/// DOS's avatar table (NETMENU1's left box cycles it, FUN_00128b3b:
/// [0x31f37] 1..13).
class DmAvatarTable {
public:
    static constexpr int count = 13;
    static constexpr int machine_soldier = 7;
    static constexpr int machine_woman = 13;

    /// Avatars 1..13 (index 0 = avatar 1).
    static const std::vector<DmAvatarLook>& all();

    /// Avatar `number` (1..13; out of range wraps to the first).
    static DmAvatarLook get(int number);

    /// The next avatar `step` away, wrapping (FUN_00128b3b's either way).
    static int step(int number, int step);

    /// The first avatar of `number`'s kind.
    static int first_of(int number);

    /// The weapon records with a gun in hand (0..11: PIPE, UZI, ASSAULT
    /// RIFLE ... PLASMA CANNON).
    static constexpr int gun_count = 12;

    /// The gun avatar `number` holds for weapon record `record` (its +0x45
    /// table, 29-byte entries: 0x31c37 AVSOL* for soldiers and terminators,
    /// 0x31adb AVFEM* for women; each a model with the body's frames): e.g.
    /// "AVSOLUZI.3D". The super UZI shows the UZI (the owner's call: DOS has
    /// no entry for it); null for any other record past 11.
    static const std::string* gun(int number, int record);

    /// The avatar a saved class stands for when no avatar was saved: the first
    /// soldier, or the machine.
    static int for_class(DmClass cls);

    /// Avatar `number` when it is one (1..13) of `cls`, else the class's
    /// default: what a server keeps of what a player asked for.
    static int resolve(int number, DmClass cls);

    /// The avatar on the wire: its index 0..12.
    static std::uint8_t to_wire(int number);

    /// A wire index read back (0..12, else the class default), checked
    /// against the class.
    static int from_wire(std::uint8_t index, DmClass cls);

    /// The avatars of `cls` (a bot picks one of them).
    static const std::vector<int>& of_class(DmClass cls);
};

}  // namespace skynet::net
