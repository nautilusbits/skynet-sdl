#include "audio/sound_event.h"

#include <cstdio>
#include <string_view>

namespace skynet::audio {

namespace {

const char* kind_name(SoundEventKind kind) {
    switch (kind) {
        case SoundEventKind::Play2D:
            return "Play2D";
        case SoundEventKind::Play3D:
            return "Play3D";
        case SoundEventKind::LoopStart:
            return "LoopStart";
        case SoundEventKind::LoopStop:
            return "LoopStop";
        case SoundEventKind::Ambient:
            return "Ambient";
    }
    return "";
}

}  // namespace

std::string SoundEvent::to_string() const {
    std::string text = kind_name(kind);
    text += ' ';
    text += name;
    if (id >= 0) {
        text += " #" + std::to_string(id);
    }
    if (position) {
        char at[96];
        std::snprintf(at, sizeof(at), " at (%.0f,%.0f,%.0f)",
                      static_cast<double>(position->x),
                      static_cast<double>(position->y),
                      static_cast<double>(position->z));
        text += at;
    }
    char gain_text[48];
    std::snprintf(gain_text, sizeof(gain_text), " gain %.3g",
                  static_cast<double>(gain));
    text += gain_text;
    if (!played) {
        text += " (not played)";
    }
    return text;
}

}  // namespace skynet::audio
