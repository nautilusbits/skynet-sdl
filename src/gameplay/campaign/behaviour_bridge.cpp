#include "gameplay/campaign/behaviour_bridge.h"

#include <cstdlib>
#include <utility>

#include "audio/sound_bank.h"
#include "audio/sound_ids.h"
#include "formats/map_file.h"
#include "gameplay/campaign/deathmatch_hooks.h"
#include "gameplay/campaign/level_pickups.h"
#include "gameplay/campaign/pilot.h"
#include "gameplay/campaign/level_targets.h"
#include "gameplay/campaign/map_robots.h"
#include "gameplay/campaign/map_states.h"
#include "gameplay/campaign/message_typing.h"
#include "gameplay/campaign/mission_end.h"
#include "gameplay/campaign/session_report.h"
#include "gameplay/campaign/session_sounds.h"
#include "gameplay/campaign/session_texts.h"
#include "gameplay/player/player_controller.h"
#include "gameplay/weapons/weapon_system.h"
#include "retroeng/core/sim_random.h"
#include "world/behaviour/behaviour_model.h"

namespace skynet::campaign {

BehaviourBridge::BehaviourBridge(const Parts& parts,
                                 std::function<void()> failed)
    : parts_(parts),
      failed_(std::move(failed)),
      destruction_(DestructionTable::load()) {}

std::optional<behaviour::ExitRequest> BehaviourBridge::take_exit() {
    return std::exchange(exit_, std::nullopt);
}

void BehaviourBridge::sound(int source, int sound_id,
                            const retroeng::Vec3& at) {
    (void)source;
    audio::SoundBank* bank = parts_.sounds.bank();
    if (sound_id >= 0 && bank != nullptr) {
        // The 0xDB-0xEC nodes (doors, buttons, levers, lifts):
        // FUN_0012f018's 3D rules.
        bank->play_dos_3d(sound_id, at);
    }
}

void BehaviourBridge::voice(int source, int voice_id,
                            const retroeng::Vec3& at) {
    (void)source;
    (void)at;
    const std::string file = parts_.texts.voice_file(voice_id);
    audio::SoundBank* bank = parts_.sounds.bank();
    if (!file.empty() && bank != nullptr) {
        bank->play_2d(file);
    }
}

void BehaviourBridge::loop_start(int source, int sound_id,
                                 const retroeng::Vec3& at) {
    MapState* state = parts_.maps.current();
    if (sound_id < 0 || state == nullptr) {
        return;
    }

    state->loops[source] = SessionLoop{sound_id, at};
    parts_.sounds.start_loop(source, sound_id, at);
}

void BehaviourBridge::loop_stop(int source) {
    if (MapState* state = parts_.maps.current()) {
        state->loops.erase(source);
    }
    parts_.sounds.stop_loop(source);
}

void BehaviourBridge::hint(int source, int index, const std::string& text) {
    (void)source;
    (void)index;
    if (text.empty()) {
        return;
    }

    // #N, #C: the pilot's name and callsign (0x12daa8).
    const std::string shown = parts_.pilot.expand(text);
    parts_.typing.start(shown, parts_.clock);
    if (SessionListener* listener = parts_.report.listener()) {
        listener->hint(shown);
    }
}

void BehaviourBridge::objective(int source, int index, int left,
                                const std::string& text) {
    (void)source;
    // 0x137fd0 types (and sounds, 0x12fa3d) only a text past 2 characters;
    // a shorter one or none is silent.
    if (text.size() > 2) {
        const std::string shown = parts_.pilot.expand(text);
        parts_.typing.start(shown, parts_.clock);
        if (SessionListener* listener = parts_.report.listener()) {
            listener->objective(shown);
        }
    }

    parts_.report.log("objective " + std::to_string(index + 1) + " done, " +
                      std::to_string(left) + " left");

    // Not DOS: say what is left, so a player at the last door with one
    // skipped knows to go back.
    if (left > 0) {
        parts_.report.status(left == 1 ? std::string("1 OBJECTIVE LEFT")
                                       : std::to_string(left) +
                                             " OBJECTIVES LEFT");
    }
}

void BehaviourBridge::mission_complete() { parts_.end.complete(parts_.clock); }

void BehaviourBridge::mission_failed(int source) {
    (void)source;
    failed_();
}

void BehaviourBridge::exit(const behaviour::ExitRequest& request) {
    if (!exit_) {
        exit_ = request;
    }
}

void BehaviourBridge::stage(int source, int stage, int stages) {
    (void)stage;
    (void)stages;
    const formats::MapFile* map = parts_.maps.map_file();
    behaviour::LevelBehaviour* behaviour = parts_.maps.behaviour();
    if (map == nullptr || behaviour == nullptr) {
        return;
    }

    const formats::MapEntity* entity = map->try_get_entity_at(source);
    if (behaviour->hp(source) <= 0.0f || entity == nullptr) {
        return;
    }

    // At the plain origin, 4r in size (0x120833).
    const retroeng::Vec3 at = behaviour::BehaviourModel::position(*entity);
    parts_.weapons.explosion(at, DestructionTable::type_zero_effect >> 7,
                             stage_blast_radius,
                             parts_.targets.dos_blast_scale(map, source));
    const int sample = audio::SoundIds::explosion1 + parts_.cosmetic.next(4);
    if (audio::SoundBank* bank = parts_.sounds.bank()) {
        bank->play_3d(sample, at);
    }
}

void BehaviourBridge::show_blast(const behaviour::DestroyEvent& e,
                                 const DestructionTable::Blast& blast) {
    // The effects on the viewer's side of the model (FUN_00124793): type 0's
    // pulled the model's radius r toward him; a listed type's r/2, all but the
    // first scattered +-r/2 across the view (FUN_001244bd).
    const formats::MapFile* map = parts_.maps.map_file();
    const float r = parts_.targets.record_radius(map, e.source);
    const weapons::Basis view = weapons::WeaponSystem::basis(
        parts_.player.yaw, parts_.player.pitch);
    const bool listed = destruction_.listed(e.destroy_type);
    const float pull = listed ? r / 2.0f : r;
    const int half = static_cast<int>(r / 2.0f);
    // The ORIGINAL look's size: the row's +8, type 0's 4r.
    const float scale =
        listed ? static_cast<float>(destruction_.spread_of(e.destroy_type)) /
                     weapons::WeaponSystem::dos_scale_unit
               : parts_.targets.dos_blast_scale(map, e.source);
    bool first = true;
    for (int fx : blast.effects) {
        if (fx <= 0) {
            continue;
        }

        retroeng::Vec3 off = retroeng::Vec3::zero();
        if (!first) {
            // The draws in C#'s order: across, then up.
            const float across =
                static_cast<float>(parts_.cosmetic.next(-half, half + 1));
            const float up =
                static_cast<float>(parts_.cosmetic.next(-half, half + 1));
            off = view.right * across + view.up * up;
        }
        parts_.weapons.explosion(e.position - view.forward * pull + off,
                                 fx >> 7, destroy_blast_radius, scale);
        first = false;
    }
}

void BehaviourBridge::blast_sound(int sound, const retroeng::Vec3& at) {
    if (sound == -2) {
        sound = audio::SoundIds::explosion1 + parts_.cosmetic.next(4);
    }
    audio::SoundBank* bank = parts_.sounds.bank();
    if (sound >= 0 && bank != nullptr) {
        bank->play_3d(sound, at);
    }
}

void BehaviourBridge::destroyed(const behaviour::DestroyEvent& e) {
    const retroeng::Vec3 at =
        e.position + retroeng::Vec3{0.0f, blast_lift, 0.0f};
    const DestructionTable::Blast blast = destruction_.blast_of(e.destroy_type);
    show_blast(e, blast);
    blast_sound(blast.sound, at);

    if (e.removed) {
        parts_.targets.unregister(e.source);
    }

    const int strength = std::abs(e.destroy_param);
    if (strength > 0) {
        if (parts_.hooks.level_blast) {
            parts_.hooks.level_blast(e.source, at, static_cast<float>(strength));
        } else {
            parts_.weapons.blast_at(at, static_cast<float>(strength));
        }
    }

    parts_.pickups.drop(e, destruction_, parts_.random, parts_.maps.current(),
                        parts_.deathmatch ? LevelPickups::Items::server
                                          : LevelPickups::Items::map,
                        parts_.hooks);
}

void BehaviourBridge::spawn(int source, int param) {
    (void)param;
    if (enemies::Robots* robots = parts_.robots.get()) {
        robots->spawn(source);
    }
}

void BehaviourBridge::water(int source, float target, bool absolute) {
    (void)source;
    MapState* state = parts_.maps.current();
    if (state != nullptr && state->water) {
        state->water->move(target, absolute);
    }
}

}  // namespace skynet::campaign
