// Port of SkyNet.Game/Net/DmAvatarTable.cs.

#include "net/dm_avatar_table.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <utility>

#include "gameplay/weapons/weapon_data.h"

namespace skynet::net {

namespace {

DmAvatarLook soldier(int n, int skin) {
    return DmAvatarLook{n, skin, "AVSOLDER.3D", "AVSOLHED.3D", "AVSOLIDB.3D",
                        "AVSOLIDH.3D", 0x132};
}

DmAvatarLook terminator(int n, int skin) {
    return DmAvatarLook{n, skin, "AVTRMNTR.3D", "AVTRMHED.3D", "AVTRMIDB.3D",
                        "AVTRMIDH.3D", 0x130};
}

DmAvatarLook woman(int n, int skin) {
    return DmAvatarLook{n, skin, "AVFEMALE.3D", "AVFEMHED.3D", "AVFEMIDB.3D",
                        "AVFEMIDH.3D", 0x125};
}

const std::vector<int>& machines() {
    static const std::vector<int> list = [] {
        std::vector<int> out;
        for (const DmAvatarLook& look : DmAvatarTable::all()) {
            if (look.machine()) {
                out.push_back(look.number);
            }
        }
        return out;
    }();
    return list;
}

const std::vector<int>& humans() {
    static const std::vector<int> list = [] {
        std::vector<int> out;
        for (const DmAvatarLook& look : DmAvatarTable::all()) {
            if (!look.machine()) {
                out.push_back(look.number);
            }
        }
        return out;
    }();
    return list;
}

}  // namespace

bool DmAvatarLook::machine() const {
    return number == DmAvatarTable::machine_soldier ||
           number == DmAvatarTable::machine_woman;
}

std::optional<std::pair<int, int>> DmAvatarLook::skin_remap() const {
    if (skin == native_skin) {
        return std::nullopt;
    }
    return std::make_pair(native_skin, skin);
}

std::string DmAvatarLook::name() const {
    return kind() + " " +
           std::to_string(number - DmAvatarTable::first_of(number) + 1);
}

std::string DmAvatarLook::kind() const {
    return number <= 3 ? "SOLDIER" : number <= 7 ? "TERMINATOR" : "WOMAN";
}

const std::vector<DmAvatarLook>& DmAvatarTable::all() {
    static const std::vector<DmAvatarLook> table = {
        soldier(1, 0x132), soldier(2, 0x133), soldier(3, 0x13d),
        terminator(4, 0x13c), terminator(5, 0x13b), terminator(6, 0x13a),
        terminator(7, 0x130),
        woman(8, 0x125), woman(9, 0x134), woman(10, 0x135), woman(11, 0x136),
        woman(12, 0x137), woman(13, 0x13e),
    };
    return table;
}

DmAvatarLook DmAvatarTable::get(int number) {
    const std::vector<DmAvatarLook>& table = all();
    return table[number >= 1 && number <= count ? static_cast<std::size_t>(number - 1)
                                                : 0];
}

int DmAvatarTable::step(int number, int step) {
    const int clamped = std::clamp(number, 1, count);
    return ((clamped - 1 + step) % count + count) % count + 1;
}

int DmAvatarTable::first_of(int number) {
    return number <= 3 ? 1 : number <= 7 ? 4 : 8;
}

const std::string* DmAvatarTable::gun(int number, int record) {
    // Records 0..11: PIPE, UZI, ASSAULT RIFLE … PLASMA CANNON.
    // The file names made once: the capture asks every frame.
    static const std::array<const char*, gun_count> names{
        "TRK", "UZI", "M16", "CHN", "SHT", "GRN",
        "RKT", "LSR", "BIG", "LSP", "LSL", "LSC"};
    static const auto files = [](const char* kind) {
        std::array<std::string, gun_count> out;
        for (std::size_t i = 0; i < out.size(); ++i) {
            out[i] = std::string(kind) + names[i] + ".3D";
        }
        return out;
    };
    static const std::array<std::string, gun_count> soldier = files("AVSOL");
    static const std::array<std::string, gun_count> woman = files("AVFEM");
    constexpr int uzi = 1;
    constexpr const char* woman_body = "AVFEMALE.3D";

    if (record == weapons::WeaponTable::super_uzi) {
        record = uzi;
    }
    if (record < 0 || record >= gun_count) {
        return nullptr;
    }

    const std::size_t i = static_cast<std::size_t>(record);
    return get(number).body == woman_body ? &woman[i] : &soldier[i];
}

int DmAvatarTable::for_class(DmClass cls) {
    return cls == DmClass::Terminator ? machine_soldier : 1;
}

int DmAvatarTable::resolve(int number, DmClass cls) {
    return number >= 1 && number <= count && get(number).cls() == cls
               ? number
               : for_class(cls);
}

std::uint8_t DmAvatarTable::to_wire(int number) {
    return static_cast<std::uint8_t>(std::clamp(number, 1, count) - 1);
}

int DmAvatarTable::from_wire(std::uint8_t index, DmClass cls) {
    return index < count ? resolve(index + 1, cls) : for_class(cls);
}

const std::vector<int>& DmAvatarTable::of_class(DmClass cls) {
    return cls == DmClass::Terminator ? machines() : humans();
}

}  // namespace skynet::net
