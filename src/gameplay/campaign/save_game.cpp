// Port of SkyNet.Game/Campaign/SaveGame.cs.

#include "gameplay/campaign/save_game.h"

#include <algorithm>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <cmath>
#include <limits>
#include <string>
#include <system_error>
#include <type_traits>
#include <utility>

#include "storage/user_folder.h"

namespace skynet::campaign {

namespace {

using formats::ByteSpan;
using enemies::RobotSnapshot;

/// A sanity cap on any length read from a file.
constexpr int max_count = 1 << 24;

constexpr std::uint8_t save_magic[8] = {'S', 'K', 'Y', 'N', 'E', 'T', 'C', 'S'};

// ---------------------------------------------------------------- the writer

class Writer {
public:
    void u8(std::uint8_t value) { bytes_.push_back(value); }
    void bool_(bool value) { u8(value ? 1 : 0); }

    void u16(std::uint16_t value) {
        u8(static_cast<std::uint8_t>(value & 0xFF));
        u8(static_cast<std::uint8_t>(value >> 8));
    }

    void u32(std::uint32_t value) {
        for (int i = 0; i < 4; ++i) {
            u8(static_cast<std::uint8_t>((value >> (8 * i)) & 0xFF));
        }
    }

    void i32(std::int32_t value) { u32(static_cast<std::uint32_t>(value)); }

    void u64(std::uint64_t value) {
        for (int i = 0; i < 8; ++i) {
            u8(static_cast<std::uint8_t>((value >> (8 * i)) & 0xFF));
        }
    }

    void i64(std::int64_t value) { u64(static_cast<std::uint64_t>(value)); }

    void f64(double value) {
        std::uint64_t bits = 0;
        std::memcpy(&bits, &value, sizeof bits);
        u64(bits);
    }

    void f32(float value) {
        std::uint32_t bits = 0;
        std::memcpy(&bits, &value, sizeof bits);
        u32(bits);
    }

    /// BinaryWriter.Write(string): a 7-bit encoded byte count, then UTF-8
    /// (the strings are ASCII).
    void string(const std::string& text) {
        std::size_t length = text.size();
        while (length >= 0x80) {
            u8(static_cast<std::uint8_t>((length & 0x7F) | 0x80));
            length >>= 7;
        }
        u8(static_cast<std::uint8_t>(length));
        bytes_.insert(bytes_.end(), text.begin(), text.end());
    }

    void append(const std::vector<std::uint8_t>& bytes) {
        bytes_.insert(bytes_.end(), bytes.begin(), bytes.end());
    }

    std::vector<std::uint8_t> take() { return std::move(bytes_); }

private:
    std::vector<std::uint8_t> bytes_;
};

// ---------------------------------------------------------------- the reader

class Reader {
public:
    explicit Reader(ByteSpan bytes) : bytes_(bytes) {}

    std::size_t remaining() const { return bytes_.size - position_; }

    std::uint8_t u8() {
        need(1);
        return bytes_[position_++];
    }

    bool bool_() { return u8() != 0; }

    std::uint16_t u16() {
        const std::uint8_t low = u8();
        const std::uint8_t high = u8();
        return static_cast<std::uint16_t>(low | (high << 8));
    }

    std::uint32_t u32() {
        std::uint32_t value = 0;
        for (int i = 0; i < 4; ++i) {
            value |= static_cast<std::uint32_t>(u8()) << (8 * i);
        }
        return value;
    }

    std::int32_t i32() { return static_cast<std::int32_t>(u32()); }

    std::uint64_t u64() {
        std::uint64_t value = 0;
        for (int i = 0; i < 8; ++i) {
            value |= static_cast<std::uint64_t>(u8()) << (8 * i);
        }
        return value;
    }

    std::int64_t i64() { return static_cast<std::int64_t>(u64()); }

    double f64() {
        const std::uint64_t bits = u64();
        double value = 0.0;
        std::memcpy(&value, &bits, sizeof value);
        return value;
    }

    float f32() {
        const std::uint32_t bits = u32();
        float value = 0.0f;
        std::memcpy(&value, &bits, sizeof value);
        return value;
    }

    std::string string() {
        std::size_t length = 0;
        int shift = 0;
        while (true) {
            const std::uint8_t byte = u8();
            if (shift > 28) {
                throw SaveFormatException(
                    "the save does not read (a string length past its end)");
            }
            length |= static_cast<std::size_t>(byte & 0x7F) << shift;
            if ((byte & 0x80) == 0) {
                break;
            }
            shift += 7;
        }
        need(length);
        std::string text(reinterpret_cast<const char*>(bytes_.data + position_),
                         length);
        position_ += length;
        return text;
    }

    ByteSpan take(std::size_t length) {
        need(length);
        const ByteSpan part(bytes_.data + position_, length);
        position_ += length;
        return part;
    }

private:
    void need(std::size_t length) {
        if (length > remaining()) {
            throw SaveFormatException("the save is cut short");
        }
    }

    ByteSpan bytes_;
    std::size_t position_ = 0;
};

// ---------------------------------------------------------------- primitives

/// FNV-1a, 64 bits.
std::uint64_t hash_bytes(ByteSpan bytes) {
    std::uint64_t hash = 14695981039346656037ULL;
    for (std::size_t i = 0; i < bytes.size; ++i) {
        hash = (hash ^ bytes[i]) * 1099511628211ULL;
    }
    return hash;
}

void write_vec(Writer& w, const retroeng::Vec3& v) {
    w.f32(v.x);
    w.f32(v.y);
    w.f32(v.z);
}

retroeng::Vec3 read_vec(Reader& r) {
    const float x = r.f32();
    const float y = r.f32();
    const float z = r.f32();
    return retroeng::Vec3{x, y, z};
}

template <typename T, typename Fn>
void write_list(Writer& w, const std::vector<T>& items, Fn write) {
    w.i32(static_cast<std::int32_t>(items.size()));
    for (const auto& item : items) {
        write(w, item);
    }
}

template <typename Fn>
auto read_list(Reader& r, Fn read)
    -> std::vector<std::decay_t<decltype(read(r))>> {
    const std::int32_t count = r.i32();
    if (count < 0 || count > max_count ||
        static_cast<std::size_t>(count) > r.remaining()) {
        throw SaveFormatException("a list of " + std::to_string(count) +
                                  " items does not fit the save");
    }
    std::vector<std::decay_t<decltype(read(r))>> items;
    items.reserve(static_cast<std::size_t>(count));
    for (std::int32_t i = 0; i < count; ++i) {
        items.push_back(read(r));
    }
    return items;
}

void write_ints(Writer& w, const std::vector<int>& values) {
    write_list(w, values,
               [](Writer& w2, int value) { w2.i32(value); });
}

std::vector<int> read_ints(Reader& r) {
    return read_list(r, [](Reader& r2) { return r2.i32(); });
}

void write_bools(Writer& w, const std::vector<bool>& values) {
    w.i32(static_cast<std::int32_t>(values.size()));
    for (const bool value : values) {
        w.bool_(value);
    }
}

std::vector<bool> read_bools(Reader& r) {
    return read_list(r, [](Reader& r2) { return r2.bool_(); });
}

void write_opt_string(Writer& w, const std::optional<std::string>& text) {
    w.bool_(text.has_value());
    if (text) {
        w.string(*text);
    }
}

std::optional<std::string> read_opt_string(Reader& r) {
    if (!r.bool_()) {
        return std::nullopt;
    }
    const std::string text = r.string();
    if (text.empty() || text.size() > 256) {
        throw SaveFormatException("an instance id that is empty or too long");
    }
    return text;
}

void write_counters(Writer& w, const StatCounters& c) {
    w.i32(c.shots);
    w.i32(c.hits);
    w.i32(c.enemies);
    w.i32(c.kills);
}

StatCounters read_counters(Reader& r) {
    StatCounters c;
    c.shots = r.i32();
    c.hits = r.i32();
    c.enemies = r.i32();
    c.kills = r.i32();
    return c;
}

bool defined_game(formats::GameKind game) {
    return game == formats::GameKind::None ||
           game == formats::GameKind::SkyNet ||
           game == formats::GameKind::FutureShock;
}

bool defined_mode(missions::PlayerMode mode) {
    return mode == missions::PlayerMode::Foot || mode == missions::PlayerMode::Jeep ||
           mode == missions::PlayerMode::Hk;
}

// ------------------------------------------------------------------- the kit

void write_kit(Writer& w, const weapons::InventoryState& k) {
    write_bools(w, k.owned);
    write_ints(w, k.pools);
    w.i32(k.primary);
    w.i32(k.thrown);
}

weapons::InventoryState read_kit(Reader& r) {
    weapons::InventoryState k;
    k.owned = read_bools(r);
    k.pools = read_ints(r);
    k.primary = r.i32();
    k.thrown = r.i32();
    return k;
}

// --------------------------------------------------------------- the behaviour

void write_behaviour(Writer& w, const behaviour::BehaviourSnapshot& b) {
    write_list(w, b.records, [](Writer& w2, const behaviour::RecordBytes& x) {
        w2.i32(x.offset);
        w2.i32(x.state);
        w2.i32(x.act);
        w2.i32(x.link);
    });
    write_list(w, b.hit_points,
               [](Writer& w2, const behaviour::HitPointSnapshot& x) {
                   w2.i32(x.offset);
                   w2.f32(x.hp);
               });
    write_ints(w, b.spent);
    write_ints(w, b.cue_spent);
    write_ints(w, b.hidden);
    write_ints(w, b.no_collide);
    write_list(w, b.movers, [](Writer& w2, const behaviour::MoverSnapshot& x) {
        w2.i32(x.offset);
        w2.f32(x.progress);
        w2.f32(x.dir);
        w2.bool_(x.running);
    });
    write_list(w, b.triggers,
               [](Writer& w2, const behaviour::TriggerSnapshot& x) {
                   w2.i32(x.offset);
                   w2.bool_(x.latched);
                   w2.bool_(x.edge_done);
                   w2.bool_(x.exit_walked);
               });
    write_list(w, b.doorways,
               [](Writer& w2, const behaviour::DoorwaySnapshot& x) {
                   w2.i32(x.offset);
                   w2.bool_(x.touching);
               });
    write_list(w, b.wrecks, [](Writer& w2, const behaviour::WreckSnapshot& x) {
        w2.i32(x.offset);
        w2.i32(x.stage);
        w2.f32(x.accum);
    });
    write_list(w, b.lights, [](Writer& w2, const behaviour::LightSnapshot& x) {
        w2.i32(x.offset);
        w2.i32(x.enable);
        w2.i32(x.intensity);
        w2.bool_(x.fx_showing);
        w2.bool_(x.fx_on);
        w2.bool_(x.announced);
    });
    w.f32(b.light_clock);
    write_list(w, b.paths,
               [](Writer& w2, const behaviour::PathVehicleSnapshot& x) {
                   w2.i32(x.id);
                   w2.bool_(x.started);
                   write_vec(w2, x.position);
                   w2.f32(x.yaw);
                   w2.i32(x.target);
                   w2.f32(x.speed);
                   w2.f32(x.target_speed);
                   w2.bool_(x.finished);
                   w2.bool_(x.dead);
               });
}

behaviour::BehaviourSnapshot read_behaviour(Reader& r) {
    behaviour::BehaviourSnapshot b;
    b.records = read_list(r, [](Reader& r2) {
        behaviour::RecordBytes x;
        x.offset = r2.i32();
        x.state = r2.i32();
        x.act = r2.i32();
        x.link = r2.i32();
        return x;
    });
    b.hit_points = read_list(r, [](Reader& r2) {
        behaviour::HitPointSnapshot x;
        x.offset = r2.i32();
        x.hp = r2.f32();
        return x;
    });
    b.spent = read_ints(r);
    b.cue_spent = read_ints(r);
    b.hidden = read_ints(r);
    b.no_collide = read_ints(r);
    b.movers = read_list(r, [](Reader& r2) {
        behaviour::MoverSnapshot x;
        x.offset = r2.i32();
        x.progress = r2.f32();
        x.dir = r2.f32();
        x.running = r2.bool_();
        return x;
    });
    b.triggers = read_list(r, [](Reader& r2) {
        behaviour::TriggerSnapshot x;
        x.offset = r2.i32();
        x.latched = r2.bool_();
        x.edge_done = r2.bool_();
        x.exit_walked = r2.bool_();
        return x;
    });
    b.doorways = read_list(r, [](Reader& r2) {
        behaviour::DoorwaySnapshot x;
        x.offset = r2.i32();
        x.touching = r2.bool_();
        return x;
    });
    b.wrecks = read_list(r, [](Reader& r2) {
        behaviour::WreckSnapshot x;
        x.offset = r2.i32();
        x.stage = r2.i32();
        x.accum = r2.f32();
        return x;
    });
    b.lights = read_list(r, [](Reader& r2) {
        behaviour::LightSnapshot x;
        x.offset = r2.i32();
        x.enable = r2.i32();
        x.intensity = r2.i32();
        x.fx_showing = r2.bool_();
        x.fx_on = r2.bool_();
        x.announced = r2.bool_();
        return x;
    });
    b.light_clock = r.f32();
    b.paths = read_list(r, [](Reader& r2) {
        behaviour::PathVehicleSnapshot x;
        x.id = r2.i32();
        x.started = r2.bool_();
        x.position = read_vec(r2);
        x.yaw = r2.f32();
        x.target = r2.i32();
        x.speed = r2.f32();
        x.target_speed = r2.f32();
        x.finished = r2.bool_();
        x.dead = r2.bool_();
        return x;
    });
    return b;
}

// ----------------------------------------------------------------- the robots

/// Sanity caps on a robot's saved numbers: a place or angle (units), a timer
/// (s).
constexpr float max_coord = 1e7f;
constexpr float max_timer = 3600.0f;

/// A robot's number: refused when NaN, infinite or beyond max_coord (a
/// crafted or damaged file; a NaN timer held a robot in one state for ever).
float finite(Reader& r) {
    const float v = r.f32();
    if (!std::isfinite(v) || std::fabs(v) > max_coord) {
        throw SaveFormatException("a robot's number out of range (" +
                                  std::to_string(v) + ")");
    }
    return v;
}

retroeng::Vec3 finite_vec(Reader& r) {
    const float x = finite(r);
    const float y = finite(r);
    const float z = finite(r);
    return retroeng::Vec3{x, y, z};
}

/// A robot's timer, finite and clamped to 0..max_timer.
float timer(Reader& r) {
    return std::clamp(finite(r), 0.0f, max_timer);
}

void write_robot(Writer& w, const RobotSnapshot& x) {
    w.i32(x.marker_offset);
    w.i32(x.spawn_source);
    write_vec(w, x.position);
    w.f32(x.yaw);
    w.f32(x.hp);
    w.bool_(x.dead);
    w.bool_(x.hidden);
    w.f32(x.dormant_distance);
    w.i32(x.death_act);
    w.bool_(x.init_done);
    w.bool_(x.alert);
}

RobotSnapshot read_robot(Reader& r) {
    RobotSnapshot x;
    x.marker_offset = r.i32();
    x.spawn_source = r.i32();
    x.position = finite_vec(r);
    x.yaw = finite(r);
    x.hp = finite(r);
    x.dead = r.bool_();
    x.hidden = r.bool_();
    x.dormant_distance = finite(r);
    x.death_act = r.i32();
    x.init_done = r.bool_();
    x.alert = r.bool_();
    return x;
}

/// A robot's IMPROVED memory: a flag byte, then its fields (format 12).
void write_memory(Writer& w, const std::optional<enemies::RobotMemory>& memory) {
    w.bool_(memory.has_value());
    if (!memory) {
        return;
    }

    const enemies::RobotMemory& m = *memory;
    w.bool_(m.last_seen.has_value());
    write_vec(w, m.last_seen.value_or(retroeng::Vec3{}));
    w.f32(m.memory_t);
    w.bool_(m.searching);
    write_vec(w, m.search_spot);
    w.f32(m.search_t);
    write_vec(w, m.wander_target);
    w.f32(m.wander_t);
    w.f32(m.back_off_t);
    w.f32(m.back_off_yaw);
    w.u64(m.rng);
}

std::optional<enemies::RobotMemory> read_memory(Reader& r) {
    if (!r.bool_()) {
        return std::nullopt;
    }

    enemies::RobotMemory m;
    const bool has_seen = r.bool_();
    const retroeng::Vec3 seen = finite_vec(r);
    if (has_seen) {
        m.last_seen = seen;
    }
    m.memory_t = timer(r);
    m.searching = r.bool_();
    m.search_spot = finite_vec(r);
    m.search_t = timer(r);
    m.wander_target = finite_vec(r);
    m.wander_t = timer(r);
    m.back_off_t = timer(r);
    m.back_off_yaw = finite(r);
    m.rng = r.u64();
    return m;
}

/// A robot's fight (format 14): a flag byte, then its fields; an optional
/// vector is a flag byte and the vector.
void write_combat(Writer& w, const std::optional<enemies::RobotCombat>& combat) {
    w.bool_(combat.has_value());
    if (!combat) {
        return;
    }

    const enemies::RobotCombat& c = *combat;
    w.bool_(c.contact);
    w.f32(c.lost_t);
    w.f32(c.react_t);
    w.f32(c.aim_err);
    write_vec(w, c.aim_dir);
    write_vec(w, c.last_feet);
    write_vec(w, c.target_vel);
    w.bool_(c.token);
    w.f32(c.token_t);
    w.i32(c.token_shots);
    w.f32(c.token_rest);
    w.bool_(c.cover.has_value());
    write_vec(w, c.cover.value_or(retroeng::Vec3{}));
    w.f32(c.cover_t);
    w.bool_(c.cover_held);
    w.f32(c.cover_rest);
    w.i32(c.cover_try);
    w.i32(c.strafe);
    w.f32(c.strafe_t);
    w.bool_(c.flank.has_value());
    write_vec(w, c.flank.value_or(retroeng::Vec3{}));
    w.i32(c.flank_side);
    w.f32(c.stale_t);
}

std::optional<enemies::RobotCombat> read_combat(Reader& r) {
    if (!r.bool_()) {
        return std::nullopt;
    }

    enemies::RobotCombat c;
    c.contact = r.bool_();
    c.lost_t = timer(r);
    c.react_t = timer(r);
    c.aim_err = timer(r);
    c.aim_dir = finite_vec(r);
    c.last_feet = finite_vec(r);
    c.target_vel = finite_vec(r);
    c.token = r.bool_();
    c.token_t = timer(r);
    c.token_shots = r.i32();
    c.token_rest = timer(r);
    const bool has_cover = r.bool_();
    const retroeng::Vec3 cover = finite_vec(r);
    if (has_cover) {
        c.cover = cover;
    }
    c.cover_t = timer(r);
    c.cover_held = r.bool_();
    c.cover_rest = timer(r);
    c.cover_try = r.i32();
    c.strafe = r.i32();
    c.strafe_t = timer(r);
    const bool has_flank = r.bool_();
    const retroeng::Vec3 flank = finite_vec(r);
    if (has_flank) {
        c.flank = flank;
    }
    c.flank_side = r.i32();
    c.stale_t = timer(r);
    return c;
}

/// A robot's search (format 15): a flag byte, then its fields.
void write_search(Writer& w, const std::optional<enemies::RobotSearch>& search) {
    w.bool_(search.has_value());
    if (!search) {
        return;
    }

    write_vec(w, search->seen_at);
    write_vec(w, search->seen_vel);
    write_vec(w, search->way);
    w.i32(search->lead);
    w.i32(search->slot);
    w.f32(search->lead_t);
}

std::optional<enemies::RobotSearch> read_search(Reader& r) {
    if (!r.bool_()) {
        return std::nullopt;
    }

    enemies::RobotSearch s;
    s.seen_at = finite_vec(r);
    s.seen_vel = finite_vec(r);
    s.way = finite_vec(r);
    s.lead = r.i32();
    s.slot = r.i32();
    s.lead_t = timer(r);
    return s;
}

/// A robot's alert (format 13): a flag byte, then the state, its timer, the
/// post and the spot.
void write_alert(Writer& w, const std::optional<enemies::RobotMemory>& memory) {
    w.bool_(memory.has_value());
    if (!memory) {
        return;
    }

    const enemies::RobotMemory& m = *memory;
    w.u8(static_cast<std::uint8_t>(m.alert));
    w.f32(m.alert_t);
    w.bool_(m.post.has_value());
    write_vec(w, m.post.value_or(retroeng::Vec3{}));
    write_vec(w, m.spot);
}

std::optional<enemies::RobotMemory> read_alert(Reader& r) {
    if (!r.bool_()) {
        return std::nullopt;
    }

    const int alert = r.u8();
    if (alert > static_cast<int>(enemies::RobotAlert::Return)) {
        throw SaveFormatException("unknown robot alert " +
                                  std::to_string(alert));
    }

    enemies::RobotMemory m;
    m.alert = static_cast<enemies::RobotAlert>(alert);
    m.alert_t = timer(r);
    const bool has_post = r.bool_();
    const retroeng::Vec3 post = finite_vec(r);
    if (has_post) {
        m.post = post;
    }
    m.spot = finite_vec(r);
    return m;
}

// ------------------------------------------------------------------- the maps

void write_map(Writer& w, const SavedMap& m, int format) {
    w.i32(m.map);
    write_behaviour(w, m.behaviour);
    write_ints(w, m.taken);
    write_ints(w, m.dead);
    write_list(w, m.loops, [](Writer& w2, const SavedLoop& l) {
        w2.i32(l.source);
        w2.i32(l.sound);
        write_vec(w2, l.at);
    });
    if (format < 3) {
        return;
    }

    write_list(w, m.drops, [](Writer& w2, const DroppedSprite& d) {
        w2.i32(d.id);
        w2.i32(d.sprite);
        write_vec(w2, d.at);
    });
    w.i32(m.next_drop);
    if (format >= 5) {
        write_ints(w, m.behaviour.turned);
    }
    if (format >= 6) {
        write_opt_string(w, m.instance);
    }
    if (format >= 10) {
        write_list(w, m.shot_off, [](Writer& w2, const SavedShotOff& x) {
            w2.i32(x.robot);
            w2.u64(x.gone);
        });
    }
}

SavedMap read_map(Reader& r, int format) {
    SavedMap m;
    m.map = r.i32();
    m.behaviour = read_behaviour(r);
    m.taken = read_ints(r);
    m.dead = read_ints(r);
    m.loops = read_list(r, [](Reader& r2) {
        SavedLoop l;
        l.source = r2.i32();
        l.sound = r2.i32();
        l.at = read_vec(r2);
        return l;
    });
    if (format < 3) {
        return m;
    }

    m.drops = read_list(r, [](Reader& r2) {
        DroppedSprite d;
        d.id = r2.i32();
        d.sprite = r2.i32();
        d.at = read_vec(r2);
        return d;
    });
    for (const DroppedSprite& d : m.drops) {
        if (d.id >= 0) {
            throw SaveFormatException("a drop with a record's id");
        }
    }
    m.next_drop = r.i32();
    if (format < 5) {
        return m;
    }

    m.behaviour.turned = read_ints(r);
    if (format < 6) {
        return m;
    }

    m.instance = read_opt_string(r);
    if (format < 10) {
        return m;
    }

    m.shot_off = read_list(r, [](Reader& r2) {
        SavedShotOff x;
        x.robot = r2.i32();
        x.gone = r2.u64();
        return x;
    });
    return m;
}

// ------------------------------------------------------------------- the body

/// Format 10's per-robot segments: hit points, shot-off bits, looks.
void read_segments(Reader& r, std::vector<RobotSnapshot>& robots) {
    struct Segments {
        std::vector<float> hp;
        std::uint64_t gone = 0;
        std::vector<std::uint8_t> senses;
    };
    const std::vector<Segments> parts = read_list(r, [](Reader& r2) {
        Segments x;
        x.hp = read_list(r2, [](Reader& r3) { return r3.f32(); });
        x.gone = r2.u64();
        x.senses = read_list(r2, [](Reader& r3) { return r3.u8(); });
        return x;
    });
    if (parts.size() != robots.size()) {
        throw SaveFormatException(
            "the robots' segment list does not match the robots");
    }

    for (std::size_t i = 0; i < parts.size(); ++i) {
        RobotSnapshot& x = robots[i];
        x.parts = parts[i].hp.empty()
                      ? std::nullopt
                      : std::optional<std::vector<float>>(parts[i].hp);
        x.gone = parts[i].gone;
        x.senses = parts[i].senses.empty()
                       ? std::nullopt
                       : std::optional<std::vector<std::uint8_t>>(
                             parts[i].senses);
    }
}

/// Format 11's soldier trail and each robot's point on it.
/// A save is a file players pass around: a trail whose head, clock or
/// stamps are out of range would index the ring out of bounds or freeze
/// the robots' clock (an int cast of NaN or 1e300), so it is refused.
void check_trail(const enemies::SavedTrail& trail) {
    using enemies::PlayerTrail;
    const double clock_limit =
        std::numeric_limits<int>::max() / PlayerTrail::stamp_rate;
    const bool clock_ok = std::isfinite(trail.clock) && trail.clock >= 0.0 &&
                          trail.clock < clock_limit;
    const bool head_ok = trail.head >= 0 && trail.head < PlayerTrail::length;
    if (!clock_ok || !head_ok) {
        throw SaveFormatException("the soldier's trail is out of range");
    }

    for (const int stamp : trail.stamps) {
        if (stamp < 0) {
            throw SaveFormatException("the soldier's trail is out of range");
        }
    }
    for (const retroeng::Vec3& point : trail.points) {
        if (!std::isfinite(point.x) || !std::isfinite(point.y) ||
            !std::isfinite(point.z)) {
            throw SaveFormatException("the soldier's trail is out of range");
        }
    }
}

void read_trail(Reader& r, SaveGame& s) {
    if (r.bool_()) {
        enemies::SavedTrail trail;
        trail.clock = r.f64();
        trail.head = r.i32();
        trail.stamps = read_ints(r);
        trail.points = read_list(r, read_vec);
        check_trail(trail);
        s.trail = trail;
    }

    struct Node {
        int node = 0;
        int stamp = 0;
    };
    const std::vector<Node> nodes = read_list(r, [](Reader& r2) {
        Node x;
        x.node = r2.i32();
        x.stamp = r2.i32();
        return x;
    });
    if (nodes.size() != s.robots.size()) {
        throw SaveFormatException(
            "the robots' trail list does not match the robots");
    }

    for (std::size_t i = 0; i < nodes.size(); ++i) {
        s.robots[i].node = nodes[i].node;
        s.robots[i].node_stamp = nodes[i].stamp;
    }
}

void write_body(Writer& w, const SaveGame& s, int format) {
    w.i32(static_cast<std::int32_t>(s.game));
    w.i32(s.mission);
    w.i32(s.map);
    w.i32(s.previous_map);
    write_vec(w, s.feet);
    w.f32(s.yaw);
    w.f32(s.pitch);
    w.bool_(s.noclip);
    w.i32(static_cast<std::int32_t>(s.vehicle));
    w.f32(s.health);
    w.f32(s.armour);
    write_kit(w, s.kit);
    write_kit(w, s.start_kit);
    w.f32(s.start_health);
    w.f32(s.start_armour);
    w.i32(s.progress.left);
    w.bool_(s.progress.complete);
    w.bool_(s.progress.failed);
    write_ints(w, s.progress.cursor);
    w.bool_(s.complete_in.has_value());
    w.f32(s.complete_in.value_or(0.0f));
    write_list(w, s.maps, [format](Writer& w2, const SavedMap& m) {
        write_map(w2, m, format);
    });
    write_list(w, s.robots, [](Writer& w2, const RobotSnapshot& x) {
        write_robot(w2, x);
    });
    w.i64(s.saved);
    if (format < 2) {
        return;
    }

    w.bool_(s.ride.has_value());
    if (s.ride) {
        const SavedVehicle& v = *s.ride;
        w.i32(static_cast<std::int32_t>(v.mode));
        w.f32(v.hull);
        w.f32(v.speed);
        w.f32(v.car_yaw);
        w.f32(v.aim_yaw);
        w.f32(v.aim_pitch);
        w.i32(v.energy);
        w.bool_(false);  // the retired overheat flag: the format keeps its byte
        w.f32(v.altitude);
    }

    if (format < 3) {
        return;
    }

    const SavedStats stats = s.stats.value_or(SavedStats{});
    w.bool_(stats.mission.has_value());
    write_counters(w, stats.mission.value_or(StatCounters{}));
    w.i32(stats.row);
    write_counters(w, stats.career);
    write_counters(w, stats.career_at_start);
    if (format < 4) {
        return;
    }

    w.bool_(s.pilot.has_value());
    if (s.pilot) {
        w.string(s.pilot->name);
        w.string(s.pilot->call_sign);
    }

    if (format < 6) {
        return;
    }

    write_opt_string(w, s.instance);
    write_opt_string(w, s.previous_instance);
    if (format < 7) {
        return;
    }

    w.bool_(s.random_state.has_value());
    w.u64(s.random_state.value_or(0));
    if (format < 8) {
        return;
    }

    write_list(w, s.robots, [](Writer& w2, const RobotSnapshot& x) {
        w2.u8(static_cast<std::uint8_t>(x.sense_count));
        w2.bool_(x.perceived);
    });
    if (format < 9) {
        return;
    }

    write_ints(w, s.seen);
    if (format < 10) {
        return;
    }

    write_list(w, s.robots, [](Writer& w2, const RobotSnapshot& x) {
        write_list(w2, x.parts.value_or(std::vector<float>{}),
                   [](Writer& w3, float hp) { w3.f32(hp); });
        w2.u64(x.gone);
        write_list(w2, x.senses.value_or(std::vector<std::uint8_t>{}),
                   [](Writer& w3, std::uint8_t look) { w3.u8(look); });
    });
    if (format < 11) {
        return;
    }

    w.bool_(s.trail.has_value());
    if (s.trail) {
        w.f64(s.trail->clock);
        w.i32(s.trail->head);
        write_ints(w, s.trail->stamps);
        write_list(w, s.trail->points, write_vec);
    }
    write_list(w, s.robots, [](Writer& w2, const RobotSnapshot& x) {
        w2.i32(x.node);
        w2.i32(x.node_stamp);
    });
    if (format < 12) {
        return;
    }

    write_list(w, s.robots, [](Writer& w2, const RobotSnapshot& x) {
        write_memory(w2, x.memory);
    });
    if (format < 13) {
        return;
    }

    write_list(w, s.robots, [](Writer& w2, const RobotSnapshot& x) {
        write_alert(w2, x.memory);
    });
    if (format < 14) {
        return;
    }

    write_list(w, s.robots, [](Writer& w2, const RobotSnapshot& x) {
        write_combat(w2, x.memory ? x.memory->combat : std::nullopt);
    });
    if (format < 15) {
        return;
    }

    write_list(w, s.robots, [](Writer& w2, const RobotSnapshot& x) {
        write_search(w2, x.memory ? x.memory->search : std::nullopt);
    });
}

/// Format 15's searches, a robot each.
void read_searches(Reader& r, std::vector<RobotSnapshot>& robots) {
    const std::vector<std::optional<enemies::RobotSearch>> searches =
        read_list(r, read_search);
    if (searches.size() != robots.size()) {
        throw SaveFormatException(
            "the robots' search list does not match the robots");
    }

    for (std::size_t i = 0; i < searches.size(); ++i) {
        if (robots[i].memory && searches[i]) {
            robots[i].memory->search = searches[i];
        }
    }
}

/// Format 14's fights, a robot each.
void read_fights(Reader& r, std::vector<RobotSnapshot>& robots) {
    const std::vector<std::optional<enemies::RobotCombat>> fights =
        read_list(r, read_combat);
    if (fights.size() != robots.size()) {
        throw SaveFormatException(
            "the robots' fight list does not match the robots");
    }

    for (std::size_t i = 0; i < fights.size(); ++i) {
        if (robots[i].memory && fights[i]) {
            robots[i].memory->combat = fights[i];
        }
    }
}

/// Format 12's IMPROVED memory, a robot each.
void read_memories(Reader& r, std::vector<RobotSnapshot>& robots) {
    const std::vector<std::optional<enemies::RobotMemory>> memories =
        read_list(r, read_memory);
    if (memories.size() != robots.size()) {
        throw SaveFormatException(
            "the robots' memory list does not match the robots");
    }

    for (std::size_t i = 0; i < memories.size(); ++i) {
        robots[i].memory = memories[i];
    }
}

/// Format 12 kept no alert: a robot that had seen him was fighting.
void fighting_if_seen(std::vector<RobotSnapshot>& robots) {
    for (RobotSnapshot& x : robots) {
        if (x.memory && x.memory->last_seen) {
            x.memory->alert = enemies::RobotAlert::Combat;
        }
    }
}

/// Format 13's alert state, a robot each.
void read_alerts(Reader& r, std::vector<RobotSnapshot>& robots) {
    const std::vector<std::optional<enemies::RobotMemory>> alerts =
        read_list(r, read_alert);
    if (alerts.size() != robots.size()) {
        throw SaveFormatException(
            "the robots' alert list does not match the robots");
    }

    for (std::size_t i = 0; i < alerts.size(); ++i) {
        if (!robots[i].memory || !alerts[i]) {
            continue;
        }

        enemies::RobotMemory& m = *robots[i].memory;
        m.alert = alerts[i]->alert;
        m.alert_t = alerts[i]->alert_t;
        m.post = alerts[i]->post;
        m.spot = alerts[i]->spot;
    }
}

SaveGame read_body(Reader& r, int format) {
    SaveGame s;
    s.game = static_cast<formats::GameKind>(r.i32());
    s.mission = r.i32();
    s.map = r.i32();
    s.previous_map = r.i32();
    s.feet = read_vec(r);
    s.yaw = r.f32();
    s.pitch = r.f32();
    s.noclip = r.bool_();
    s.vehicle = static_cast<missions::PlayerMode>(r.i32());
    s.health = r.f32();
    s.armour = r.f32();
    s.kit = read_kit(r);
    s.start_kit = read_kit(r);
    s.start_health = r.f32();
    s.start_armour = r.f32();
    s.progress.left = r.i32();
    s.progress.complete = r.bool_();
    s.progress.failed = r.bool_();
    s.progress.cursor = read_ints(r);
    const bool has_complete = r.bool_();
    const float complete_in = r.f32();
    s.complete_in =
        has_complete ? std::optional<float>(complete_in) : std::nullopt;
    s.maps = read_list(
        r, [format](Reader& r2) { return read_map(r2, format); });
    s.robots = read_list(r, [](Reader& r2) { return read_robot(r2); });
    s.saved = r.i64();
    if (format >= 2 && r.bool_()) {
        SavedVehicle ride;
        ride.mode = static_cast<missions::PlayerMode>(r.i32());
        ride.hull = r.f32();
        ride.speed = r.f32();
        ride.car_yaw = r.f32();
        ride.aim_yaw = r.f32();
        ride.aim_pitch = r.f32();
        ride.energy = r.i32();
        r.bool_();  // the retired overheat flag
        ride.altitude = r.f32();
        if (!defined_mode(ride.mode) || ride.mode == missions::PlayerMode::Foot) {
            throw SaveFormatException(
                "unknown vehicle mode " +
                std::to_string(static_cast<int>(ride.mode)));
        }
        s.ride = ride;
    }

    if (format >= 3) {
        SavedStats stats;
        const bool has_row = r.bool_();
        const StatCounters row = read_counters(r);
        stats.mission =
            has_row ? std::optional<StatCounters>(row) : std::nullopt;
        stats.row = r.i32();
        stats.career = read_counters(r);
        stats.career_at_start = read_counters(r);
        s.stats = stats;
    }

    if (format >= 4 && r.bool_()) {
        const std::string name = r.string();
        const std::string call_sign = r.string();
        if (name.size() > static_cast<std::size_t>(Pilot::max_length * 4) ||
            call_sign.size() >
                static_cast<std::size_t>(Pilot::max_length * 4)) {
            throw SaveFormatException("a pilot's name too long");
        }
        s.pilot = Pilot{name, call_sign};
    }

    if (format >= 6) {
        s.instance = read_opt_string(r);
        s.previous_instance = read_opt_string(r);
    }

    if (format >= 7) {
        const bool has = r.bool_();
        const std::uint64_t state = r.u64();
        s.random_state =
            has ? std::optional<std::uint64_t>(state) : std::nullopt;
    }

    if (format >= 8) {
        struct Sense {
            int count = 0;
            bool perceived = false;
        };
        const std::vector<Sense> senses = read_list(r, [](Reader& r2) {
            Sense sense;
            sense.count = r2.u8() & 3;
            sense.perceived = r2.bool_();
            return sense;
        });
        if (senses.size() != s.robots.size()) {
            throw SaveFormatException(
                "the robots' perception list does not match the robots");
        }
        for (std::size_t i = 0; i < senses.size(); ++i) {
            s.robots[i].sense_count = senses[i].count;
            s.robots[i].perceived = senses[i].perceived;
        }
    }

    if (format >= 9) {
        s.seen = read_ints(r);
    }

    if (format >= 10) {
        read_segments(r, s.robots);
    }

    if (format >= 11) {
        read_trail(r, s);
    }

    if (format >= 12) {
        read_memories(r, s.robots);
    }

    if (format == 12) {
        fighting_if_seen(s.robots);
    }

    if (format >= 13) {
        read_alerts(r, s.robots);
    }

    if (format >= 14) {
        read_fights(r, s.robots);
    }

    if (format >= 15) {
        read_searches(r, s.robots);
    }

    if (!defined_game(s.game) || s.game == formats::GameKind::None) {
        throw SaveFormatException(
            "unknown game " +
            std::to_string(static_cast<int>(s.game)));
    }

    return s;
}

// -------------------------------------------------------------------- header

struct Header {
    int format = 0;
    std::string label;
};

Header read_header(Reader& r) {
    for (const std::uint8_t expected : save_magic) {
        if (r.u8() != expected) {
            throw SaveFormatException("not a save file");
        }
    }

    const int format = r.u16();
    if (format < SaveFile::oldest_version || format > SaveFile::version) {
        throw SaveFormatException(
            "save format " + std::to_string(format) + ", this build reads " +
            std::to_string(SaveFile::oldest_version) + " to " +
            std::to_string(SaveFile::version));
    }

    Header header;
    header.format = format;
    header.label = r.string();
    return header;
}

std::string saved_time_text(std::int64_t ticks) {
    const std::time_t seconds = static_cast<std::time_t>(unix_seconds_of(ticks));
    std::tm tm{};
#if defined(_WIN32)
    gmtime_s(&tm, &seconds);
#else
    gmtime_r(&seconds, &tm);
#endif
    char text[32] = {};
    std::snprintf(text, sizeof text, "%04d-%02d-%02d %02d:%02d",
                  tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday, tm.tm_hour,
                  tm.tm_min);
    return text;
}

/// A file's bytes; nullopt with `error` set when it cannot be read.
std::optional<std::vector<std::uint8_t>> read_file(const std::string& path,
                                                   std::string& error) {
    std::ifstream in(std::filesystem::u8path(path), std::ios::binary);
    if (!in) {
        error = "cannot open " + path;
        return std::nullopt;
    }
    std::vector<std::uint8_t> bytes{std::istreambuf_iterator<char>(in),
                                    std::istreambuf_iterator<char>()};
    if (in.bad()) {
        error = "cannot read " + path;
        return std::nullopt;
    }
    return bytes;
}

}  // namespace

// ------------------------------------------------------------------ SaveGame

std::int64_t unix_seconds_of(std::int64_t ticks) {
    // A corrupt save's ticks must not overflow the subtraction.
    constexpr std::int64_t lowest =
        std::numeric_limits<std::int64_t>::min() + unix_epoch_ticks;
    ticks = std::max(ticks, lowest);
    const std::int64_t delta = ticks - unix_epoch_ticks;
    std::int64_t seconds = delta / ticks_per_second;
    if (delta < 0 && delta % ticks_per_second != 0) {
        --seconds;
    }
    return seconds;
}

std::int64_t ticks_of_unix_seconds(std::int64_t seconds) {
    return unix_epoch_ticks + seconds * ticks_per_second;
}

std::string SaveGame::label() const {
    std::string text;
    if (mission > 0) {
        text += "MISSION " + std::to_string(ordinal()) + " ";
    }
    char map_text[16] = {};
    std::snprintf(map_text, sizeof map_text, "MAP %03d", map);
    text += map_text;
    text += "  ";
    text += saved_time_text(saved);
    return text;
}

int SaveGame::ordinal() const {
    // Future Shock's table skips 4 and 8: mission 7 is the 6th.
    const missions::MissionTable table = missions::MissionTable::playable(game);
    const std::optional<missions::Mission> found = table.by_number(mission);
    return found ? table.index_of(*found) + 1 : mission;
}

bool SaveGame::operator==(const SaveGame& other) const {
    return game == other.game && mission == other.mission && map == other.map &&
           previous_map == other.previous_map && feet == other.feet &&
           yaw == other.yaw && pitch == other.pitch &&
           noclip == other.noclip && vehicle == other.vehicle &&
           health == other.health && armour == other.armour &&
           kit == other.kit && start_kit == other.start_kit &&
           start_health == other.start_health &&
           start_armour == other.start_armour &&
           progress == other.progress &&
           complete_in == other.complete_in && maps == other.maps &&
           robots == other.robots && saved == other.saved &&
           ride == other.ride && stats == other.stats &&
           pilot == other.pilot && instance == other.instance &&
           previous_instance == other.previous_instance &&
           random_state == other.random_state && seen == other.seen &&
           trail == other.trail;
}

// ------------------------------------------------------------------ SaveFile

std::vector<std::uint8_t> SaveFile::write(const SaveGame& save) {
    return write(save, version);
}

std::vector<std::uint8_t> SaveFile::write(const SaveGame& save, int format) {
    if (format < oldest_version || format > version) {
        throw std::out_of_range("not a format this build writes");
    }

    Writer body_writer;
    write_body(body_writer, save, format);
    const std::vector<std::uint8_t> body = body_writer.take();

    Writer file;
    for (const std::uint8_t byte : save_magic) {
        file.u8(byte);
    }
    file.u16(static_cast<std::uint16_t>(format));
    file.string(save.label());
    file.i32(static_cast<std::int32_t>(body.size()));
    file.u64(hash_bytes(ByteSpan(body)));
    file.append(body);
    return file.take();
}

SaveGame SaveFile::read(ByteSpan bytes) {
    Reader r(bytes);
    const Header header = read_header(r);
    const std::int32_t length = r.i32();
    const std::uint64_t hash = r.u64();
    if (length < 0 || static_cast<std::size_t>(length) > r.remaining()) {
        throw SaveFormatException("the save is cut short");
    }

    const ByteSpan body = r.take(static_cast<std::size_t>(length));
    if (hash_bytes(body) != hash) {
        throw SaveFormatException("the save is damaged");
    }

    Reader b(body);
    SaveGame save = read_body(b, header.format);
    if (b.remaining() != 0) {
        throw SaveFormatException("the save has bytes past its end");
    }
    return save;
}

std::optional<std::string> SaveFile::read_label(ByteSpan bytes) {
    try {
        Reader r(bytes);
        return read_header(r).label;
    } catch (const SaveFormatException&) {
        return std::nullopt;
    }
}

// ----------------------------------------------------------------- SaveSlots

SaveSlots::SaveSlots(std::string folder) : folder_(std::move(folder)) {}

std::string SaveSlots::default_folder(formats::GameKind game) {
    const std::filesystem::path root =
        std::filesystem::u8path(storage::user_folder()) / "saves";
    const std::filesystem::path folder =
        game == formats::GameKind::FutureShock ? root / "shock" : root;
    return folder.u8string();
}

std::string SaveSlots::path_of(int slot) const {
    return (std::filesystem::u8path(folder_) /
            ("slot" + std::to_string(slot) + ".sav"))
        .u8string();
}

std::optional<std::string> SaveSlots::label(int slot) const {
    if (slot < 0 || slot >= count) {
        return std::nullopt;
    }

    const std::string path = path_of(slot);
    std::error_code error;
    if (!std::filesystem::exists(std::filesystem::u8path(path), error)) {
        return std::nullopt;
    }

    std::string reason;
    const std::optional<std::vector<std::uint8_t>> bytes =
        read_file(path, reason);
    if (!bytes) {
        return std::nullopt;
    }
    return SaveFile::read_label(ByteSpan(*bytes));
}

std::optional<std::string> SaveSlots::write(int slot, const SaveGame& save) {
    if (slot < 0 || slot >= count) {
        return "no slot " + std::to_string(slot);
    }

    const std::filesystem::path path = std::filesystem::u8path(path_of(slot));
    std::filesystem::path temp = path;
    temp += ".tmp";
    try {
        std::error_code error;
        std::filesystem::create_directories(path.parent_path(), error);
        if (error) {
            return error.message();
        }

        const std::vector<std::uint8_t> bytes = SaveFile::write(save);
        {
            std::ofstream out(temp, std::ios::binary | std::ios::trunc);
            if (!out) {
                return "cannot write " + temp.u8string();
            }
            out.write(reinterpret_cast<const char*>(bytes.data()),
                      static_cast<std::streamsize>(bytes.size()));
            out.close();
            if (!out) {
                std::error_code ignored;
                std::filesystem::remove(temp, ignored);
                return "cannot write " + temp.u8string();
            }
        }

        // File.Move(temp, path, overwrite: true).
        std::filesystem::rename(temp, path, error);
        if (error) {
            std::error_code ignored;
            std::filesystem::remove(path, ignored);
            std::error_code second;
            std::filesystem::rename(temp, path, second);
            if (second) {
                std::filesystem::remove(temp, ignored);
                return second.message();
            }
        }
        return std::nullopt;
    } catch (const std::exception& e) {
        // A failed delete leaves the temporary file; the slot itself is
        // untouched.
        std::error_code ignored;
        std::filesystem::remove(temp, ignored);
        return e.what();
    }
}

SaveGame SaveSlots::read(int slot) const {
    const std::string path = path_of(slot);
    std::error_code error;
    if (slot < 0 || slot >= count ||
        !std::filesystem::exists(std::filesystem::u8path(path), error)) {
        throw SaveFormatException("slot " + std::to_string(slot) +
                                  " is empty");
    }

    std::string reason;
    const std::optional<std::vector<std::uint8_t>> bytes =
        read_file(path, reason);
    if (!bytes) {
        throw SaveFormatException("slot " + std::to_string(slot) +
                                  " does not read (" + reason + ")");
    }
    return SaveFile::read(ByteSpan(*bytes));
}

}  // namespace skynet::campaign
