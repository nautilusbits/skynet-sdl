#include "editor/sound_usage.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <limits>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "data/game_tables.h"
#include "formats/ais_data.h"
#include "audio/player_sounds.h"
#include "audio/sound_bank.h"
#include "audio/sound_ids.h"
#include "world/behaviour/act_rules.h"
#include "gameplay/campaign/game_session.h"
#include "gameplay/campaign/pickup_table.h"
#include "world/missions/torpedo_ride.h"
#include "assets/mods/sprite_models.h"
#include "net/motion_detector.h"
#include "gameplay/vehicles/vehicle_controller.h"
#include "gameplay/vehicles/vehicle_rig.h"
#include "world/water/water_breath.h"
#include "gameplay/weapons/weapon_data.h"
#include "gameplay/weapons/weapon_system.h"
#include "gameplay/weapons/scanner.h"

namespace skynet::editor {
namespace {

bool same(std::string_view a, std::string_view b) {
    if (a.size() != b.size()) {
        return false;
    }
    for (std::size_t i = 0; i < a.size(); ++i) {
        const auto left = static_cast<unsigned char>(a[i]);
        const auto right = static_cast<unsigned char>(b[i]);
        if (std::tolower(left) != std::tolower(right)) {
            return false;
        }
    }
    return true;
}

std::string hex_byte(int value) {
    char text[8];
    std::snprintf(text, sizeof(text), "0x%02X", value);
    return text;
}

void add(std::vector<SoundUse>& uses, const std::set<int>& ids, int id,
         std::string_view kind, const std::string& what) {
    if (id < 0 || ids.find(id) == ids.end()) {
        return;
    }
    uses.push_back(SoundUse{std::string(kind),
                            ids.size() > 1
                                ? what + " (id " + std::to_string(id) + ")"
                                : what});
}

/// The SOUND ops' ids reachable from a script's first op (both ways of each
/// IF), in the order the walk meets them.
void script_sounds(const formats::AisData& ais, std::uint32_t start,
                   std::vector<int>& out) {
    std::set<std::uint32_t> seen;
    std::vector<std::uint32_t> open{start};
    while (!open.empty()) {
        const std::uint32_t va = open.back();
        open.pop_back();
        if (!seen.insert(va).second) {
            continue;
        }
        const auto found = ais.ops().find(va);
        if (found == ais.ops().end()) {
            continue;
        }
        const formats::AisOp& op = found->second;
        switch (op.kind) {
            case formats::AisOpKind::End:
                continue;
            case formats::AisOpKind::Goto:
                open.push_back(op.target);
                continue;
            case formats::AisOpKind::If:
                open.push_back(op.target);
                break;
            case formats::AisOpKind::Sound:
                out.push_back(op.a);
                break;
            default:
                break;
        }
        open.push_back(op.next());
    }
}

/// The ids the game code plays itself, with what plays them.
std::vector<std::pair<int, std::string>> code_ids() {
    using audio::PlayerSounds;
    using audio::SoundIds;
    std::vector<std::pair<int, std::string>> ids;
    ids.emplace_back(campaign::PickupTable::sound, "pickup");
    ids.emplace_back(campaign::BehaviourBridge::objective_sound,
                     "objective message");
    ids.emplace_back(campaign::MissionEnd::death_sound, "player death");
    ids.emplace_back(missions::TorpedoRide::sound, "torpedo ride");
    ids.emplace_back(vehicles::VehicleController::sound_car_start,
                     "vehicle start");
    ids.emplace_back(weapons::Scanner::sweep_sound,
                     "motion detector sweep");
    ids.emplace_back(water::WaterBreath::splash_sound, "water splash");
    ids.emplace_back(water::WaterBreath::drown_sound, "drowning");
    ids.emplace_back(water::WaterBreath::bubbles_sound, "bubbles");
    ids.emplace_back(water::WaterBreath::get_air_sound, "getting air");
    ids.emplace_back(PlayerSounds::left_wade, "wading, left foot");
    ids.emplace_back(PlayerSounds::right_wade, "wading, right foot");
    ids.emplace_back(weapons::WeaponSystem::bounce_sound,
                     "grenade bounce");
    ids.emplace_back(formats::AisData::trap_sound, "dormant trap");
    ids.emplace_back(SoundIds::explosion1, "explosion (1 of 4)");
    ids.emplace_back(SoundIds::explosion1 + 1, "explosion (2 of 4)");
    ids.emplace_back(SoundIds::explosion1 + 2, "explosion (3 of 4)");
    ids.emplace_back(SoundIds::explosion1 + 3, "explosion (4 of 4)");
    const std::array<int, 4>& landing = PlayerSounds::landing();
    for (std::size_t s = 0; s < landing.size(); ++s) {
        ids.emplace_back(landing[s], "landing, surface " + std::to_string(s));
    }
    const std::array<int, 4>& left = PlayerSounds::left_foot();
    for (std::size_t s = 0; s < left.size(); ++s) {
        ids.emplace_back(left[s], "left foot, surface " + std::to_string(s));
    }
    const std::array<int, 4>& right = PlayerSounds::right_foot();
    for (std::size_t s = 0; s < right.size(); ++s) {
        ids.emplace_back(right[s], "right foot, surface " + std::to_string(s));
    }
    for (int id : PlayerSounds::pain_grunts()) {
        ids.emplace_back(id, "pain grunt");
    }
    return ids;
}

std::uint16_t read_u16(const std::vector<std::uint8_t>& bytes,
                       std::size_t at) {
    return static_cast<std::uint16_t>(bytes[at]) |
           static_cast<std::uint16_t>(bytes[at + 1]) << 8;
}

std::uint32_t read_u32(const std::vector<std::uint8_t>& bytes,
                       std::size_t at) {
    return static_cast<std::uint32_t>(bytes[at]) |
           static_cast<std::uint32_t>(bytes[at + 1]) << 8 |
           static_cast<std::uint32_t>(bytes[at + 2]) << 16 |
           static_cast<std::uint32_t>(bytes[at + 3]) << 24;
}

bool ends_with_wav(std::string_view name) {
    return name.size() >= 4 && same(name.substr(name.size() - 4), ".WAV");
}

}  // namespace

std::vector<int> SoundUsage::ids(std::string_view sample) {
    std::vector<int> found;
    const std::array<std::string_view, 126>& names =
        audio::SoundIds::names();
    for (std::size_t i = 0; i < names.size(); ++i) {
        if (same(names[i], sample)) {
            found.push_back(static_cast<int>(i));
        }
    }
    return found;
}

std::vector<SoundUse> SoundUsage::uses(std::string_view sample) {
    const std::shared_ptr<const formats::AisData> ais =
        data::GameTables::ais();
    const std::shared_ptr<const std::vector<data::WeaponRow>> weapons =
        data::GameTables::weapons();
    const std::shared_ptr<const std::vector<data::AmmoRow>> ammo_rows =
        data::GameTables::ammo();
    const std::shared_ptr<const std::vector<data::DestructionRow>>
        destruction_rows = data::GameTables::destruction();
    static const formats::AisData empty{formats::AisData::Build{}, {}, {}, {},
                                        {}};
    static const std::vector<data::WeaponRow> no_weapons;
    static const std::vector<data::AmmoRow> no_ammo;
    static const std::vector<data::DestructionRow> no_destruction;
    return uses(sample, weapons ? *weapons : no_weapons,
                ammo_rows ? *ammo_rows : no_ammo, ais ? *ais : empty,
                destruction_rows ? *destruction_rows : no_destruction);
}

std::vector<SoundUse> SoundUsage::uses(
    std::string_view sample, const std::vector<data::WeaponRow>& weapons,
    const std::vector<data::AmmoRow>& ammo_rows, const formats::AisData& ais,
    const std::vector<data::DestructionRow>& destruction_rows) {
    const std::vector<int> found = ids(sample);
    const std::set<int> id_set(found.begin(), found.end());
    std::vector<SoundUse> uses;

    // Weapons and ammo: their sound columns.
    for (const data::WeaponRow& w : weapons) {
        std::string name;
        if (w.index >= 0 &&
            w.index < weapons::WeaponTable::weapon_count) {
            name = weapons::WeaponTable::names()[w.index];
        } else {
            name = std::to_string(w.index);
        }
        const std::string what = std::to_string(w.index) + " " + name;
        add(uses, id_set, w.fire_sound, weapon, what + ": fire");
        add(uses, id_set, w.select_sound, weapon, what + ": select");
        add(uses, id_set, w.dry_sound, weapon, what + ": dry fire");
    }

    for (const data::AmmoRow& a : ammo_rows) {
        const std::string what =
            std::to_string(a.index) + " " + a.family;
        add(uses, id_set, a.fire_sound, SoundUsage::ammo, what + ": fire");
        add(uses, id_set, a.impact_sound, SoundUsage::ammo,
            what + ": impact");
    }

    // Robots: the engine loop, the frame events, the script's SOUND ops.
    for (const formats::EnemyType& t : ais.types()) {
        const std::string name = std::to_string(t.index) + " " +
                                 (t.name.empty() ? "-" : t.name);
        add(uses, id_set, t.engine_sound.value_or(-1), robot,
            name + ": engine");
        std::set<int> events;
        for (const formats::AisFrameEvent& e : t.events) {
            if (events.insert(e.sound).second) {
                add(uses, id_set, e.sound, robot, name + ": animation frame");
            }
        }
        std::vector<int> script;
        if (t.script_va) {
            script_sounds(ais, *t.script_va, script);
        }
        std::set<int> seen;
        for (int id : script) {
            if (seen.insert(id).second) {
                add(uses, id_set, id, robot, name + ": script");
            }
        }
    }

    // Acts (doors, buttons, levers, lifts) and destruction rows.
    std::map<int, int> acts(
        std::begin(behaviour::ActRules::sound_one_shot()),
        std::end(behaviour::ActRules::sound_one_shot()));
    for (const auto& [act_id, id] : acts) {
        add(uses, id_set, id, SoundUsage::act,
            hex_byte(act_id) + " sound cue (doors, buttons, lifts)");
    }

    for (const data::DestructionRow& d : destruction_rows) {
        add(uses, id_set, d.sound, SoundUsage::destruction,
            "row " + std::to_string(d.index));
    }

    // Burning sprites' loops, then the game code's own.
    const std::map<int, int>& sprites =
        campaign::SessionSounds::sprite_sounds();
    for (const auto& [sprite_index, id] : sprites) {
        add(uses, id_set, id, SoundUsage::sprite,
            mods::SpriteModels::key_of(sprite_index) + " burning loop");
    }

    for (const auto& [id, what] : code_ids()) {
        add(uses, id_set, id, SoundUsage::game, what);
    }

    if (same(vehicles::VehicleRig::hit_sound, sample)) {
        uses.push_back(
            SoundUse{std::string(SoundUsage::game), "vehicle hit, robot hit"});
    }
    return uses;
}

std::optional<SampleFormat> SampleFormat::of(
    std::string_view name, const std::vector<std::uint8_t>& bytes) {
    if (!ends_with_wav(name)) {
        return SampleFormat{audio::SoundBank::raw_rate, 8, 1,
                            static_cast<int>(bytes.size())};
    }

    // RIFF chunks after "RIFF size WAVE": "fmt " (format, channels, rate, ...,
    // bits) and "data".
    constexpr std::size_t header = 12;
    constexpr std::size_t chunk_head = 8;
    constexpr std::size_t fmt_size = 16;
    if (bytes.size() < header || std::memcmp(bytes.data(), "RIFF", 4) != 0 ||
        std::memcmp(bytes.data() + 8, "WAVE", 4) != 0) {
        return std::nullopt;
    }

    int channels = 0;
    int rate = 0;
    int bits = 0;
    std::size_t off = header;
    while (off + chunk_head <= bytes.size()) {
        const std::uint32_t raw = read_u32(bytes, off + 4);
        const std::size_t size = std::min<std::size_t>(
            raw, static_cast<std::size_t>(
                     std::numeric_limits<int>::max()));
        const bool is_fmt = std::memcmp(bytes.data() + off, "fmt ", 4) == 0;
        const bool is_data = std::memcmp(bytes.data() + off, "data", 4) == 0;
        off += chunk_head;
        if (is_fmt && off + fmt_size <= bytes.size()) {
            channels = read_u16(bytes, off + 2);
            rate = static_cast<int>(read_u32(bytes, off + 4));
            bits = read_u16(bytes, off + 14);
        } else if (is_data && channels > 0 && bits > 0) {
            const int frame_bytes = channels * bits / 8;
            const std::size_t capped =
                std::min(size, bytes.size() - off);
            return SampleFormat{
                rate, bits, channels,
                frame_bytes > 0
                    ? static_cast<int>(capped / static_cast<std::size_t>(
                                                     frame_bytes))
                    : 0};
        }

        const std::size_t step = size + (size & 1);
        if (step > bytes.size() || off > bytes.size() - step) {
            break;
        }
        off += step;
    }
    return std::nullopt;
}

}  // namespace skynet::editor
