#include "gameplay/campaign/session_sounds.h"

#include <cmath>
#include <utility>

#include "formats/map_file.h"
#include "gameplay/player/player_controller.h"
#include "retroeng/core/sim_random.h"
#include "world/behaviour/behaviour_model.h"

namespace skynet::campaign {

const std::map<int, int>& SessionSounds::sprite_sounds() {
    static const std::map<int, int> sounds{
        {206 * 128 + 1, 63},  {208 * 128 + 2, 63},  {208 * 128 + 3, 63},
        {216 * 128 + 5, 83},  {216 * 128 + 11, 83}, {216 * 128 + 12, 83},
        {218 * 128 + 0, 83},  {218 * 128 + 1, 83},  {218 * 128 + 2, 63},
        {218 * 128 + 3, 63},
    };
    return sounds;
}

void SessionSounds::start_loop(int source, int id, const retroeng::Vec3& at) {
    if (bank_ == nullptr) {
        return;
    }

    if (std::unique_ptr<audio::SoundBank::LoopHandle> handle =
            bank_->play_dos_loop_3d(id, at)) {
        loops_[source] = std::move(handle);
    }
}

void SessionSounds::stop_loop(int source) {
    const auto found = loops_.find(source);
    if (found == loops_.end()) {
        return;
    }

    if (found->second) {
        found->second->stop();
    }
    loops_.erase(found);
}

void SessionSounds::stop_loops() {
    for (auto& entry : loops_) {
        if (entry.second) {
            entry.second->stop();
        }
    }
    loops_.clear();
}

void SessionSounds::start_sprite_loops(const formats::MapFile& map) {
    for (const formats::MapEntity& entity : map.entities()) {
        if (entity.variant() != formats::MapEntityVariant::Sprite ||
            entity.act_type != 0 || entity.is_marker()) {
            continue;
        }
        const auto sound = sprite_sounds().find(entity.sprite_index);
        if (sound == sprite_sounds().end() ||
            loops_.find(entity.file_offset) != loops_.end()) {
            continue;
        }
        start_loop(entity.file_offset, sound->second,
                   behaviour::BehaviourModel::position(entity));
    }
}

void SessionSounds::walk(const player::PlayerController& p, float dt) {
    if (p.mover != nullptr || p.noclip) {
        return;
    }

    const retroeng::Vec3 ahead{-std::sin(p.yaw), 0.0f, -std::cos(p.yaw)};
    const retroeng::Vec3 horizontal{p.velocity.x, 0.0f, p.velocity.z};
    const float forward = retroeng::dot(horizontal, ahead);
    body_sounds_.clear();
    body_.tick(dt, forward, p.on_floor(),
               p.on_floor() ? 0.0f : p.velocity.y, p.landed_speed(),
               p.wading() && !p.submerged(), p.submerged(), body_sounds_);
    if (bank_ != nullptr) {
        for (const audio::BodySound& sound : body_sounds_) {
            bank_->play_dos_2d(sound.id, sound.overlap);
        }
    }
}

void SessionSounds::grunt(retroeng::SimRandom& cosmetic) {
    int grunt = audio::PlayerSounds::pain_grunt(cosmetic.next(16));
    if (bank_ == nullptr) {
        return;
    }

    // Future Shock alone (no SkyNET folder) has grunt1 only: it stands in
    // for the rest.
    if (bank_->get(grunt) == nullptr) {
        grunt = audio::PlayerSounds::pain_grunts()[0];
    }
    bank_->play_dos_2d(grunt, audio::SoundBank::DosOverlap::Skip);
}

void SessionSounds::once(int id, float clock,
                         const std::optional<retroeng::Vec3>& at) {
    if (bank_ == nullptr) {
        return;
    }

    const auto found = until_.find(id);
    if (found != until_.end() && clock < found->second) {
        return;
    }

    const std::shared_ptr<const retroeng::audio::Sound> sound = bank_->get(id);
    float seconds = 0.0f;
    if (sound && sound->sample_rate() > 0) {
        seconds = static_cast<float>(sound->frames()) /
                  static_cast<float>(sound->sample_rate());
    }
    until_[id] = clock + seconds;
    if (at) {
        bank_->play_3d(id, *at);
    } else {
        bank_->play_2d(id);
    }
}

}  // namespace skynet::campaign
