#include "world/behaviour/behaviour_events.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <utility>

namespace skynet::behaviour {

std::vector<std::string> EffectLog::drain() {
    std::vector<std::string> copy = std::move(effects);
    effects.clear();
    return copy;
}

std::string EffectLog::hex(int offset) {
    char text[16];
    std::snprintf(text, sizeof(text), "%05x",
                  static_cast<unsigned>(offset));
    return std::string(text);
}

void EffectLog::sound(int source, int sound_id, const retroeng::Vec3& at) {
    effects.push_back("snd" + std::to_string(sound_id));
    if (next_ != nullptr) next_->sound(source, sound_id, at);
}

void EffectLog::voice(int source, int voice_id, const retroeng::Vec3& at) {
    effects.push_back("voice" + std::to_string(voice_id));
    if (next_ != nullptr) next_->voice(source, voice_id, at);
}

void EffectLog::loop_start(int source, int sound_id,
                           const retroeng::Vec3& at) {
    effects.push_back("loop" + std::to_string(sound_id));
    if (next_ != nullptr) next_->loop_start(source, sound_id, at);
}

void EffectLog::loop_stop(int source) { if (next_ != nullptr) next_->loop_stop(source); }

void EffectLog::hint(int source, int index, const std::string& text) {
    effects.push_back("hint" + std::to_string(index));
    if (next_ != nullptr) next_->hint(source, index, text);
}

void EffectLog::objective(int source, int index, int left,
                          const std::string& text) {
    effects.push_back("obj" + std::to_string(index));
    if (next_ != nullptr) next_->objective(source, index, left, text);
}

void EffectLog::mission_complete() {
    if (next_ != nullptr) next_->mission_complete();
}

void EffectLog::mission_failed(int source) {
    effects.push_back("fail");
    if (next_ != nullptr) next_->mission_failed(source);
}

void EffectLog::exit(const ExitRequest& request) {
    effects.push_back("exit" +
                      (request.back()
                           ? std::string("back")
                           : std::to_string(request.target_map)) +
                      "/" + std::to_string(request.marker_set));
    if (next_ != nullptr) next_->exit(request);
}

void EffectLog::mover_start(int source, MoverFamily family, int axis,
                            float travel, float speed) {
    const char* fam = "rot";
    switch (family) {
        case MoverFamily::Slide:
            fam = "slide";
            break;
        case MoverFamily::Swing:
            fam = "swing";
            break;
        case MoverFamily::Jump:
            fam = "jump";
            break;
        case MoverFamily::Slide5F:
            fam = "slide5f";
            break;
        case MoverFamily::Rot:
        default:
            fam = "rot";
            break;
    }
    const long long rounded = std::llrint(travel);
    char text[64];
    std::snprintf(text, sizeof(text), "move@%05x:%s%c%c%lld",
                  static_cast<unsigned>(source), fam,
                  "XYZ"[std::clamp(axis, 0, 2)], rounded < 0 ? '-' : '+',
                  std::llabs(rounded));
    effects.push_back(text);
    if (next_ != nullptr) next_->mover_start(source, family, axis, travel, speed);
}

void EffectLog::mover_stop(int source) { if (next_ != nullptr) next_->mover_stop(source); }

void EffectLog::spin(int source) {
    effects.push_back("spin@" + hex(source));
    if (next_ != nullptr) next_->spin(source);
}

void EffectLog::stage(int source, int stage, int stages) {
    effects.push_back("break@" + hex(source) + ":" + std::to_string(stage));
    if (next_ != nullptr) next_->stage(source, stage, stages);
}

void EffectLog::destroyed(const DestroyEvent& e) {
    effects.push_back("destroyed@" + hex(e.source));
    if (next_ != nullptr) next_->destroyed(e);
}

void EffectLog::demolish(int source, float hp) {
    effects.push_back("demolish@" + hex(source));
    if (next_ != nullptr) next_->demolish(source, hp);
}

void EffectLog::light(int source, const std::string& op, bool on,
                      int intensity, bool announce) {
    if (announce) {
        effects.push_back("light_" + op + "@" + hex(source));
    }
    if (next_ != nullptr) next_->light(source, op, on, intensity, announce);
}

void EffectLog::water(int source, float target, bool absolute) {
    if (absolute) {
        effects.push_back("waterabs");
    } else {
        char text[32];
        std::snprintf(text, sizeof(text), "water%c%lld",
                      target <= 0.0f ? '+' : '-',
                      static_cast<long long>(std::llround(std::fabs(target))));
        effects.push_back(text);
    }
    if (next_ != nullptr) next_->water(source, target, absolute);
}

void EffectLog::spawn(int source, int param) {
    effects.push_back("spawn@" + hex(source));
    if (next_ != nullptr) next_->spawn(source, param);
}

void EffectLog::path_start(int source) {
    effects.push_back("path@" + hex(source));
    if (next_ != nullptr) next_->path_start(source);
}

void EffectLog::path_end(int source) {
    effects.push_back("path@" + hex(source));
    if (next_ != nullptr) next_->path_end(source);
}

void EffectLog::pad(int source) { if (next_ != nullptr) next_->pad(source); }

}  // namespace skynet::behaviour
