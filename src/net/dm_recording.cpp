#include "net/dm_recording.h"

#include <utility>

#include "gameplay/campaign/game_session.h"
#include "gameplay/campaign/soldier.h"
#include "gameplay/player/player_controller.h"
#include "net/dm_protocol.h"
#include "net/dm_text.h"
#include "retroeng/core/log.h"
#include "retroeng/core/net_demo.h"

namespace skynet::net {

DmRecording::DmRecording(const campaign::GameSession& session,
                         const DmLink& link, const DmBodies& bodies)
    : session_(session), link_(link), bodies_(bodies) {}

DmRecording::~DmRecording() = default;

std::string DmRecording::start(std::string path, const formats::GameData* data,
                               const std::string& name,
                               const std::optional<int>& bot_seed,
                               double now) {
    if (recorder_ != nullptr) {
        return "Already recording " + recorder_->path;
    }
    demo_ = std::make_unique<retroeng::NetDemoData>(NetDemo::create(
        data, link_.is_host() ? NetDemoRole::Host : NetDemoRole::Client,
        link_.local_id(), name, link_.settings()));
    if (bot_seed.has_value()) {
        demo_->set_field(NetDemo::key_bot_seed, std::to_string(*bot_seed));
    }

    recorder_ = std::make_unique<NetDemoRecorder>(*demo_, std::move(path));
    recorder_->clock = now;
    return "";
}

std::unique_ptr<NetDemoRecorder> DmRecording::stop() {
    return std::move(recorder_);
}

void DmRecording::set_clock(double now) {
    if (recorder_ != nullptr) {
        recorder_->clock = now;
    }
}

bool DmRecording::keyframe_due() const {
    return recorder_ != nullptr && recorder_->keyframe_due();
}

void DmRecording::keyframe(const Local& local, const std::string& name) {
    NetDemoRecorder& recorder = *recorder_;
    if (!recorder.started()) {
        recorder.demo.set_field(NetDemo::key_local_id,
                                std::to_string(link_.local_id()));
        recorder.demo.set_field(NetDemo::key_local_name, name);
        NetDemo::set_rules(recorder.demo, link_.settings());
        retroeng::Log::info(
            "Demo", "recording " + recorder.path + ": player " +
                        std::to_string(link_.local_id()) + " on " +
                        dm_text::map_tag(link_.settings().map));
    }
    recorder.keyframe(packed(local));
}

std::vector<std::uint8_t> DmRecording::packed(const Local& local) {
    const campaign::Soldier& soldier = session_.soldier();
    const std::string round_text = local.round_over.value_or(std::string());
    const std::vector<std::uint8_t> state = NetDemoLocal::write_state(
        writer_, local.spawned, soldier.health, soldier.armour, local.dead,
        round_text);
    std::vector<std::uint8_t> pose;
    if (local.spawned) {
        pose = local_pose(soldier.alive() ? 0 : DmProtocol::flag_dead,
                          local.car_yaw, local.weapon);
    }

    return NetDemo::keyframe(
        link_.local_id(), link_.settings(), link_.players(), link_.pickups(),
        link_.time_left(), link_.match_running(), link_.vehicles(),
        [this](const DmPlayer& who) { return pose_of(who); },
        local.overlay.has_value() ? &*local.overlay : nullptr,
        local.round_over, &state, local.spawned ? &pose : nullptr);
}

NetDemoPlayerPose DmRecording::pose_of(const DmPlayer& who) const {
    int flags = 0;
    if (const DmAvatar* body = bodies_.find(who.id)) {
        flags = body->flags & ~DmProtocol::flag_firing;
    }

    float car = who.yaw;
    for (const auto& [key, vehicle] : link_.vehicles()) {
        (void)key;
        if (vehicle.driver == who.id) {
            car = vehicle.yaw;
            break;
        }
    }
    return NetDemoPlayerPose{who.position, who.yaw, who.pitch, flags, car};
}

std::vector<std::uint8_t> DmRecording::local_pose(int flags, float car_yaw,
                                                  int weapon) {
    const player::PlayerController& player = session_.player();
    return NetDemoLocal::write_pose(writer_, player.position, player.yaw,
                                    player.pitch, player.eye, flags, car_yaw,
                                    weapon);
}

void DmRecording::message(const std::uint8_t* data, std::size_t size) {
    if (recorder_ != nullptr) {
        recorder_->message(data, size);
    }
}

void DmRecording::fire(int weapon, const retroeng::Vec3& from,
                       const retroeng::Vec3& dir) {
    if (recorder_ != nullptr) {
        recorder_->local(NetDemoLocal::write_fire(writer_, weapon, from, dir));
    }
}

void DmRecording::hit(int victim, float points, int weapon) {
    if (recorder_ != nullptr) {
        recorder_->local(
            NetDemoLocal::write_hit(writer_, victim, points, weapon));
    }
}

void DmRecording::pose(int flags, float car_yaw, int weapon) {
    if (recorder_ != nullptr && recorder_->pose_due()) {
        recorder_->local(local_pose(flags, car_yaw, weapon));
    }
}

}  // namespace skynet::net
