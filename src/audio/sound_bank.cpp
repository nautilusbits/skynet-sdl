#include "audio/sound_bank.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <utility>

#include "retroeng/audio/bus.h"
#include "retroeng/audio/spatial.h"
#include "retroeng/core/log.h"
#include "formats/bsa.h"
#include "formats/game_data.h"
#include "audio/sound_ids.h"

namespace skynet::audio {

namespace {

std::string upper_ascii(std::string_view text) {
    std::string result(text);
    for (char& c : result) {
        if (c >= 'a' && c <= 'z') {
            c = static_cast<char>(c - 'a' + 'A');
        }
    }
    return result;
}

std::uint32_t read_u32(const std::uint8_t* p) {
    return static_cast<std::uint32_t>(p[0]) |
           (static_cast<std::uint32_t>(p[1]) << 8) |
           (static_cast<std::uint32_t>(p[2]) << 16) |
           (static_cast<std::uint32_t>(p[3]) << 24);
}

std::uint16_t read_u16(const std::uint8_t* p) {
    return static_cast<std::uint16_t>(
        static_cast<std::uint16_t>(p[0]) |
        (static_cast<std::uint16_t>(p[1]) << 8));
}

bool tag_is(const std::uint8_t* p, const char* tag) {
    return std::memcmp(p, tag, 4) == 0;
}

bool ends_with_wav(std::string_view name) {
    if (name.size() < 4) {
        return false;
    }
    const std::string_view tail = name.substr(name.size() - 4);
    return tail[0] == '.' &&
           (tail[1] == 'W' || tail[1] == 'w') &&
           (tail[2] == 'A' || tail[2] == 'a') &&
           (tail[3] == 'V' || tail[3] == 'v');
}

}  // namespace

SoundBank::SoundBank(Mixer& mixer, ReadFn read, SoundMods* mods)
    : mixer_(&mixer), read_(std::move(read)), mods_(mods) {}

SoundBank::~SoundBank() {
    // The stops are asynchronous: the mixer keeps each sound until its voice
    // ended, so none is freed while mixed.
    stop_all();
}

std::unique_ptr<SoundBank> SoundBank::open(Mixer& mixer,
                                           const formats::GameData& data) {
    if (!data.exists(archive)) {
        return nullptr;
    }
    auto bank = std::make_unique<SoundBank>(mixer, ReadFn{});
    bank->owned_ = data.open_archive(archive);
    const auto [front, variant] = data.front_archive(archive);
    if (front != data.path_of(archive)) {
        bank->fallback_ = formats::BsaArchive::open(front, variant);
    }

    // The game's own sound first, SkyNET's for the names it lacks.
    const formats::BsaArchive* archive_ptr = bank->owned_.get();
    const formats::BsaArchive* fallback_ptr = bank->fallback_.get();
    bank->read_ = [archive_ptr, fallback_ptr](std::string_view name)
        -> std::optional<std::vector<std::uint8_t>> {
        std::optional<std::vector<std::uint8_t>> bytes = archive_ptr->read(name);
        if (!bytes && fallback_ptr) {
            bytes = fallback_ptr->read(name);
        }
        return bytes;
    };
    bank->mods_ = &SoundMods::mounted();
    return bank;
}

int SoundBank::loop_count() const {
    int count = 0;
    for (const auto& tracked : tracked_) {
        if (tracked->loop) {
            ++count;
        }
    }
    return count;
}

float SoundBank::db_to_linear(float db) {
    return std::pow(10.0f, db / 20.0f);
}

std::shared_ptr<const retroeng::audio::Sound> SoundBank::get(
    std::string_view name, bool loop) {
    std::shared_ptr<retroeng::VirtualFileSystem> mods;
    if (mods_ != nullptr) {
        mods = mods_->files();
    }
    if (mods != cache_mods_) {
        cache_.clear();
        cache_mods_ = mods;
    }

    const std::string key = upper_ascii(name);
    auto found = cache_.find(key);
    if (found == cache_.end()) {
        const EffectiveSample effective =
            SoundMods::effective(mods.get(), name, read_);
        if (effective.origin != SoundMods::dos) {
            retroeng::Log::info("Mods",
                                std::string(name) + " plays " + effective.origin);
        }

        CacheEntry entry;
        entry.once = effective.sound;
        if (effective.sound) {
            entry.loop = std::make_shared<retroeng::audio::Sound>(
                effective.sound->samples(), effective.sound->channels(),
                effective.sound->sample_rate(), Looping::Forever);
        }
        found = cache_.emplace(key, std::move(entry)).first;
    }

    return loop ? found->second.loop : found->second.once;
}

std::shared_ptr<const retroeng::audio::Sound> SoundBank::get(int id,
                                                             bool loop) {
    const std::optional<std::string_view> name = SoundIds::name_of(id);
    return name ? get(*name, loop) : nullptr;
}

std::shared_ptr<retroeng::audio::Sound> SoundBank::decode(
    std::string_view name, const std::vector<std::uint8_t>& bytes,
    Looping looping) {
    if (bytes.empty()) {
        return nullptr;
    }

    if (ends_with_wav(name)) {
        return decode_wav(bytes, looping);
    }
    return std::make_shared<retroeng::audio::Sound>(
        retroeng::audio::Sound::from_pcm(bytes.data(), bytes.size(), 1,
                                         raw_rate, 8, looping));
}

std::shared_ptr<retroeng::audio::Sound> SoundBank::decode_wav(
    const std::uint8_t* data, std::size_t size, Looping looping) {
    if (data == nullptr || size < 44 || !tag_is(data, "RIFF") ||
        !tag_is(data + 8, "WAVE")) {
        return nullptr;
    }

    int channels = 0;
    int rate = 0;
    int bits = 0;
    std::size_t off = 12;
    while (off + 8 <= size) {
        const std::uint8_t* id = data + off;
        const std::uint32_t raw_size = read_u32(data + off + 4);
        const int chunk_size = static_cast<int>(
            std::min<std::uint32_t>(raw_size, std::numeric_limits<int>::max()));
        off += 8;
        if (tag_is(id, "fmt ") && off + 16 <= size) {
            if (read_u16(data + off) != 1) {
                return nullptr;
            }

            channels = read_u16(data + off + 2);
            rate = static_cast<int>(read_u32(data + off + 4));
            bits = read_u16(data + off + 14);
        } else if (tag_is(id, "data")) {
            if (channels < 1 || channels > 2 || rate <= 0 ||
                (bits != 8 && bits != 16)) {
                return nullptr;
            }

            const std::size_t length =
                std::min<std::size_t>(static_cast<std::size_t>(chunk_size),
                                      size - off);
            const std::size_t frame_bytes =
                static_cast<std::size_t>(channels * bits / 8);
            const std::size_t used = length / frame_bytes * frame_bytes;
            return std::make_shared<retroeng::audio::Sound>(
                retroeng::audio::Sound::from_pcm(data + off, used, channels,
                                                 rate, bits, looping));
        }

        off += static_cast<std::size_t>(chunk_size) +
               static_cast<std::size_t>(chunk_size & 1);
    }

    return nullptr;
}

VoiceHandle SoundBank::play_2d(int id, float volume_db) {
    const std::optional<std::string_view> name = SoundIds::name_of(id);
    return name ? play_2d(*name, volume_db, id) : VoiceHandle::none();
}

VoiceHandle SoundBank::play_2d(std::string_view name, float volume_db) {
    return play_2d(name, volume_db, -1);
}

VoiceHandle SoundBank::play_interface(std::string_view name, float volume_db) {
    return play_2d(name, volume_db, -1, retroeng::audio::Bus::Interface);
}

VoiceHandle SoundBank::play_2d(std::string_view name, float volume_db, int id,
                               retroeng::audio::Bus bus) {
    const skynet::data::SoundEventRow row = event(name);
    const float gain = db_to_linear(volume_db) * static_cast<float>(row.volume);
    const std::shared_ptr<const retroeng::audio::Sound> sound = get(name);
    const VoiceHandle voice =
        sound ? mixer_->play(sound, gain, 0.0f, static_cast<float>(row.pitch),
                             row.priority, bus)
              : VoiceHandle::none();
    report(SoundEvent{SoundEventKind::Play2D, std::string(name), id,
                      std::nullopt, gain, !voice.is_none()});
    return voice;
}

bool SoundBank::paused() const {
    return mixer_->is_bus_paused(retroeng::audio::Bus::Effects);
}

void SoundBank::set_paused(bool value) {
    mixer_->set_bus_paused(retroeng::audio::Bus::Effects, value);
}

VoiceHandle SoundBank::play_dos_2d(int id, DosOverlap overlap) {
    const std::optional<std::string_view> name = SoundIds::name_of(id);
    if (!name) {
        return VoiceHandle::none();
    }

    const skynet::data::SoundEventRow row = event(*name);
    const float gain =
        SoundIds::dos_gain(id) * static_cast<float>(row.volume);
    const auto old = dos_2d_.find(id);
    if (overlap != DosOverlap::Always && old != dos_2d_.end() &&
        mixer_->is_playing(old->second)) {
        if (overlap == DosOverlap::Skip) {
            report(SoundEvent{SoundEventKind::Play2D, std::string(*name), id,
                              std::nullopt, gain, false});
            return VoiceHandle::none();
        }

        mixer_->stop(old->second);
    }

    const std::shared_ptr<const retroeng::audio::Sound> sound = get(*name);
    const VoiceHandle voice =
        sound ? mixer_->play(sound, gain, 0.0f,
                             SoundIds::dos_rate(id) *
                                 static_cast<float>(row.pitch),
                             row.priority)
              : VoiceHandle::none();
    dos_2d_[id] = voice;
    report(SoundEvent{SoundEventKind::Play2D, std::string(*name), id,
                      std::nullopt, gain, !voice.is_none()});
    return voice;
}

VoiceHandle SoundBank::play_3d(int id, const Vec3& position,
                               float volume_db) {
    const std::optional<std::string_view> name = SoundIds::name_of(id);
    return name ? play_3d(*name, position, volume_db, id) : VoiceHandle::none();
}

VoiceHandle SoundBank::play_3d(std::string_view name, const Vec3& position,
                               float volume_db) {
    return play_3d(name, position, volume_db, -1);
}

VoiceHandle SoundBank::play_3d(std::string_view name, const Vec3& position,
                               float volume_db, int id) {
    const skynet::data::SoundEventRow row = event(name);
    const float max = reach(row, dos_far);
    const float distance = retroeng::distance(listener_, position);
    const std::shared_ptr<const retroeng::audio::Sound> sound = get(name);
    if (distance >= max || !sound) {
        report(SoundEvent{SoundEventKind::Play3D, std::string(name), id,
                          position,
                          db_to_linear(volume_db) *
                              static_cast<float>(row.volume),
                          false});
        return VoiceHandle::none();
    }

    auto tracked = std::make_unique<Tracked>();
    tracked->sound = sound;
    tracked->name = std::string(name);
    tracked->id = id;
    tracked->position = position;
    tracked->volume =
        db_to_linear(volume_db) * static_cast<float>(row.volume);
    tracked->pitch = static_cast<float>(row.pitch);
    tracked->priority = row.priority;
    tracked->unit = std::min(dos_near, max);
    tracked->max = max;
    tracked->dos = true;
    if (make_room(distance, row.priority)) {
        tracked->voice = mixer_->play(
            sound, emitter(*tracked, distance, Looping::Once), row.priority);
    }
    const VoiceHandle voice = tracked->voice;
    const float gain = tracked->volume;
    if (!voice.is_none()) {
        tracked_.push_back(std::move(tracked));
    }

    report(SoundEvent{SoundEventKind::Play3D, std::string(name), id, position,
                      gain, !voice.is_none()});
    return voice;
}

VoiceHandle SoundBank::play_dos_3d(int id, const Vec3& position,
                                   Placed kind) {
    const std::optional<std::string_view> name = SoundIds::name_of(id);
    if (!name) {
        return VoiceHandle::none();
    }

    const skynet::data::SoundEventRow row = event(*name);
    const float gain =
        SoundIds::dos_gain(id) * static_cast<float>(row.volume);
    float max = reach(row, dos_far);
    if (rules == Rules::Dos) {
        kind = Placed::Plain;
    }
    if (kind == Placed::RobotMove) {
        max = std::min(max, move_reach);
    }

    const float distance = retroeng::distance(listener_, position);
    const std::shared_ptr<const retroeng::audio::Sound> sound = get(*name);
    if (distance >= max || !sound || !move_room(kind, distance)) {
        report(SoundEvent{SoundEventKind::Play3D, std::string(*name), id,
                          position, gain, false});
        return VoiceHandle::none();
    }

    auto tracked = std::make_unique<Tracked>();
    tracked->sound = sound;
    tracked->name = std::string(*name);
    tracked->id = id;
    tracked->position = position;
    tracked->volume = kind != Placed::Plain ? gain * muffle(position) : gain;
    tracked->pitch = SoundIds::dos_rate(id) * static_cast<float>(row.pitch);
    tracked->priority = row.priority;
    tracked->unit = std::min(dos_near, max);
    tracked->max = max;
    tracked->dos = true;
    tracked->kind = kind;
    if (make_room(distance, row.priority)) {
        tracked->voice = mixer_->play(
            sound, emitter(*tracked, distance, Looping::Once), row.priority);
    }
    const VoiceHandle voice = tracked->voice;
    if (!voice.is_none()) {
        tracked_.push_back(std::move(tracked));
    }

    report(SoundEvent{SoundEventKind::Play3D, std::string(*name), id, position,
                      gain, !voice.is_none()});
    return voice;
}

std::unique_ptr<SoundBank::LoopHandle> SoundBank::play_loop_3d(
    int id, const Vec3& position, float volume_db) {
    const std::optional<std::string_view> name = SoundIds::name_of(id);
    if (!name) {
        return nullptr;
    }

    const skynet::data::SoundEventRow row = event(*name);
    const std::shared_ptr<const retroeng::audio::Sound> sound =
        get(*name, row.loop);
    if (!sound) {
        return nullptr;
    }

    const float max = reach(row, loop_max_distance);
    auto tracked = std::make_unique<Tracked>();
    tracked->sound = sound;
    tracked->name = std::string(*name);
    tracked->id = id;
    tracked->position = position;
    tracked->volume =
        db_to_linear(volume_db) * static_cast<float>(row.volume);
    tracked->pitch = static_cast<float>(row.pitch);
    tracked->priority = row.priority;
    tracked->unit = std::min(loop_unit_size, max);
    tracked->max = max;
    tracked->loop = true;
    tracked->once = !row.loop;
    tracked->gated = true;
    return start_loop(std::move(tracked));
}

std::unique_ptr<SoundBank::LoopHandle> SoundBank::play_dos_loop_3d(
    int id, const Vec3& position) {
    const std::optional<std::string_view> name = SoundIds::name_of(id);
    if (!name) {
        return nullptr;
    }

    const skynet::data::SoundEventRow row = event(*name);
    const std::shared_ptr<const retroeng::audio::Sound> sound =
        get(*name, row.loop);
    if (!sound) {
        return nullptr;
    }

    const float max = reach(row, dos_far);
    auto tracked = std::make_unique<Tracked>();
    tracked->sound = sound;
    tracked->name = std::string(*name);
    tracked->id = id;
    tracked->position = position;
    tracked->volume = SoundIds::dos_gain(id) * static_cast<float>(row.volume);
    tracked->pitch = SoundIds::dos_rate(id) * static_cast<float>(row.pitch);
    tracked->priority = row.priority;
    tracked->unit = std::min(dos_near, max);
    tracked->max = max;
    tracked->loop = true;
    tracked->once = !row.loop;
    tracked->gated = true;
    tracked->dos = true;
    return start_loop(std::move(tracked));
}

std::unique_ptr<SoundBank::LoopHandle> SoundBank::start_loop(
    std::unique_ptr<Tracked> tracked) {
    const std::shared_ptr<Tracked> shared(std::move(tracked));
    Tracked& entry = *shared;
    tracked_.push_back(shared);
    gate(entry, retroeng::distance(listener_, entry.position));
    report(SoundEvent{SoundEventKind::LoopStart, entry.name, entry.id,
                      entry.position, entry.volume, !entry.gated});
    return std::make_unique<LoopHandle>(*this, shared);
}

void SoundBank::LoopHandle::set_position(const Vec3& value) {
    tracked_->position = value;
    if (!tracked_->gated) {
        bank_->mixer_->set_emitter_position(tracked_->voice, value);
    }
}

void SoundBank::LoopHandle::set_rate(float value) {
    rate_ = value;
    tracked_->pitch = pitch_ * value;
    if (!tracked_->gated) {
        bank_->mixer_->set_pitch(tracked_->voice, tracked_->pitch);
    }
}

VoiceHandle SoundBank::LoopHandle::voice() const {
    return audible() ? tracked_->voice : VoiceHandle::none();
}

bool SoundBank::LoopHandle::audible() const {
    return !tracked_->gated && !tracked_->removed;
}

void SoundBank::play_ambient(int id, float volume_db) {
    const std::optional<std::string_view> name = SoundIds::name_of(id);
    if (name) {
        play_ambient(*name, volume_db);
    }
}

void SoundBank::play_ambient(std::string_view name, float volume_db) {
    if (upper_ascii(name) == upper_ascii(ambient_name_) &&
        mixer_->is_playing(ambient_)) {
        return;
    }

    stop_ambient();
    const skynet::data::SoundEventRow row = event(name);
    const float gain = db_to_linear(volume_db) * static_cast<float>(row.volume);
    ambient_sound_ = get(name, row.loop);
    if (ambient_sound_) {
        ambient_ = mixer_->play(ambient_sound_, gain, 0.0f,
                                static_cast<float>(row.pitch), row.priority);
    }
    ambient_name_ = std::string(name);
    report(SoundEvent{SoundEventKind::Ambient, std::string(name), -1,
                      std::nullopt, gain, !ambient_.is_none()});
}

void SoundBank::stop_ambient() {
    mixer_->stop(ambient_);
    ambient_ = VoiceHandle::none();
    ambient_sound_.reset();
    ambient_name_.clear();
}

void SoundBank::set_listener(const Vec3& position, const Vec3& forward,
                             const Vec3& up) {
    mixer_->set_listener(position, forward, up);
    forward_ = forward;
    update(position);
}

void SoundBank::update(const Vec3& listener) {
    listener_ = listener;
    const float loop_limit = nearest_loops_limit(listener);
    for (std::size_t i = tracked_.size(); i-- > 0;) {
        Tracked& tracked = *tracked_[i];
        const float distance = retroeng::distance(listener, tracked.position);
        if (tracked.loop) {
            gate(tracked, distance);
            if (!tracked.gated) {
                const bool heard = !tracked.dos || distance <= loop_limit;
                mixer_->set_volume(
                    tracked.voice,
                    heard ? tracked.volume * extra_falloff(tracked, distance)
                          : 0.0f);
            }
        } else if (!mixer_->is_playing(tracked.voice)) {
            tracked_.erase(tracked_.begin() +
                           static_cast<std::ptrdiff_t>(i));
        } else {
            mixer_->set_volume(tracked.voice,
                               tracked.volume *
                                   extra_falloff(tracked, distance));
        }
    }
}

float SoundBank::nearest_loops_limit(const Vec3& listener) const {
    std::array<float, dos_voices> nearest{};
    nearest.fill(std::numeric_limits<float>::infinity());
    int count = 0;
    for (const auto& tracked : tracked_) {
        if (!tracked->loop || !tracked->dos || tracked->removed) {
            continue;
        }

        const float d = retroeng::distance(listener, tracked->position);
        if (d > tracked->max) {
            continue;
        }

        ++count;
        for (int k = 0; k < dos_voices; ++k) {
            if (d < nearest[static_cast<std::size_t>(k)]) {
                for (int m = dos_voices - 1; m > k; --m) {
                    nearest[static_cast<std::size_t>(m)] =
                        nearest[static_cast<std::size_t>(m - 1)];
                }

                nearest[static_cast<std::size_t>(k)] = d;
                break;
            }
        }
    }

    return count <= dos_voices
               ? std::numeric_limits<float>::infinity()
               : nearest[static_cast<std::size_t>(dos_voices - 1)];
}

float SoundBank::extra_falloff(const Tracked& tracked,
                               float distance) const {
    if (distance > tracked.max) {
        return 0.0f;
    }
    if (tracked.dos) {
        return dos_behind(tracked.position - listener_, forward_);
    }
    return distance <= tracked.unit ? 1.0f : tracked.unit / distance;
}

retroeng::audio::Emitter3D SoundBank::emitter(const Tracked& tracked,
                                              float distance,
                                              Looping loop) const {
    retroeng::audio::Emitter3D emitter;
    emitter.position = tracked.position;
    emitter.min_distance = tracked.unit;
    emitter.max_distance = tracked.max;
    emitter.rolloff = tracked.dos ? retroeng::audio::Rolloff::Linear
                                  : retroeng::audio::Rolloff::Inverse;
    emitter.volume = tracked.volume * extra_falloff(tracked, distance);
    emitter.loop = loop;
    emitter.pitch = tracked.pitch;
    return emitter;
}

float SoundBank::dos_behind(const Vec3& offset, const Vec3& forward) {
    const retroeng::Vec2 o{offset.x, offset.z};
    const retroeng::Vec2 f{forward.x, forward.z};
    if (o.length() < dos_centre || f.length_squared() < 1e-8f) {
        return 1.0f;
    }

    const float cos_angle = std::clamp(
        retroeng::dot(retroeng::normalize(o), retroeng::normalize(f)), -1.0f,
        1.0f);
    const float degrees = std::acos(cos_angle) * 180.0f / 3.14159265358979f;
    return degrees <= 90.0f ? 1.0f : 1.0f - (degrees - 90.0f) / 180.0f;
}

float SoundBank::muffle(const Vec3& position) const {
    const bool other_floor =
        std::fabs(position.y - listener_.y) >= storey_height;
    const bool walled = occluded && occluded(listener_, position);
    if (walled) {
        return other_floor ? floor_wall_gain : wall_gain;
    }

    return other_floor ? floor_gain : 1.0f;
}

bool SoundBank::move_room(Placed kind, float distance) {
    if (kind != Placed::RobotMove) {
        return true;
    }

    Tracked* farthest = nullptr;
    float far = -1.0f;
    int playing = 0;
    for (const auto& t : tracked_) {
        if (t->kind != Placed::RobotMove || t->removed ||
            !mixer_->is_playing(t->voice)) {
            continue;
        }

        ++playing;
        const float d = retroeng::distance(listener_, t->position);
        if (d > far) {
            far = d;
            farthest = t.get();
        }
    }

    if (playing < move_voices) {
        return true;
    }

    if (farthest == nullptr || far <= distance) {
        return false;
    }

    remove(*farthest);
    return true;
}

float SoundBank::dos_fade(float distance) {
    return retroeng::audio::spatial::attenuation(
        distance, dos_near, dos_far, retroeng::audio::Rolloff::Linear);
}

bool SoundBank::make_room(float distance, int priority) {
    Tracked* farthest = nullptr;
    float far = -1.0f;
    int playing = 0;
    for (const auto& tracked : tracked_) {
        if (tracked->loop || !tracked->dos || tracked->removed ||
            !mixer_->is_playing(tracked->voice)) {
            continue;
        }

        ++playing;
        const float d = retroeng::distance(listener_, tracked->position);
        if (farthest == nullptr || tracked->priority < farthest->priority ||
            (tracked->priority == farthest->priority && d > far)) {
            far = d;
            farthest = tracked.get();
        }
    }

    if (playing < dos_voices) {
        return true;
    }

    if (farthest == nullptr || farthest->priority > priority ||
        (farthest->priority == priority && far <= distance)) {
        return false;
    }

    remove(*farthest);
    return true;
}

void SoundBank::gate(Tracked& tracked, float distance) {
    const float gate_distance =
        tracked.max + (tracked.dos ? dos_gate_margin : loop_gate_margin);
    if (tracked.spent && distance > gate_distance) {
        tracked.spent = false;
    }

    if (tracked.gated && !tracked.spent && distance <= tracked.max) {
        tracked.voice =
            mixer_->play(tracked.sound,
                         emitter(tracked, distance,
                                 tracked.once ? Looping::Once
                                              : Looping::Forever),
                         tracked.priority);
        tracked.gated = tracked.voice.is_none();
    } else if (!tracked.gated &&
               (distance > gate_distance ||
                !mixer_->is_playing(tracked.voice))) {
        // Past the gate, or its voice was stolen (or a once-only loop ended):
        // wait to be near again.
        tracked.spent =
            tracked.once && !mixer_->is_playing(tracked.voice);
        mixer_->stop(tracked.voice);
        tracked.gated = true;
    }
}

void SoundBank::remove(Tracked& tracked) {
    if (tracked.removed) {
        return;
    }

    tracked.removed = true;
    mixer_->stop(tracked.voice);

    // Kept alive past the erase: the report below still reads it.
    std::shared_ptr<Tracked> keep;
    for (std::size_t i = 0; i < tracked_.size(); ++i) {
        if (tracked_[i].get() == &tracked) {
            keep = tracked_[i];
            tracked_.erase(tracked_.begin() +
                           static_cast<std::ptrdiff_t>(i));
            break;
        }
    }
    if (tracked.loop) {
        report(SoundEvent{SoundEventKind::LoopStop, tracked.name, tracked.id,
                          tracked.position, tracked.volume, true});
    }
}

void SoundBank::stop_all() {
    while (!tracked_.empty()) {
        remove(*tracked_.back());
    }

    stop_ambient();
}

skynet::data::SoundEventRow SoundBank::event(std::string_view name) const {
    return mods_ != nullptr ? mods_->event(name)
                            : skynet::data::SoundEventRow::make_default("");
}

float SoundBank::reach(const skynet::data::SoundEventRow& row, float own) {
    return row.range > 0 ? static_cast<float>(row.range) : own;
}

void SoundBank::report(const SoundEvent& event) {
    if (trace) {
        trace(event);
    }
}

}  // namespace skynet::audio
