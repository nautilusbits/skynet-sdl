// Port of the shared part of SkyNet.Game/Net/DmProtocol.cs.

#include "net/dm_protocol.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <iterator>
#include <limits>
#include <vector>

#include "retroeng/core/sha256.h"
#include "net/dm_avatar_table.h"
#include "net/dm_state.h"

namespace skynet::net {

namespace {

/// Decodes one code point of `text` at `i`; `size` is how many bytes it took
/// (at least 1). Malformed input decodes to U+FFFD and takes one byte.
char32_t decode(std::string_view text, std::size_t i, std::size_t& size) {
    const auto byte = [&](std::size_t at) {
        return static_cast<unsigned char>(text[at]);
    };
    const unsigned char first = byte(i);
    size = 1;
    if (first < 0x80) {
        return first;
    }

    std::size_t need = 0;
    char32_t value = 0;
    if ((first & 0xE0) == 0xC0) {
        need = 1;
        value = first & 0x1F;
    } else if ((first & 0xF0) == 0xE0) {
        need = 2;
        value = first & 0x0F;
    } else if ((first & 0xF8) == 0xF0) {
        need = 3;
        value = first & 0x07;
    } else {
        return 0xFFFD;
    }

    if (i + need >= text.size()) {
        return 0xFFFD;
    }

    for (std::size_t k = 1; k <= need; ++k) {
        const unsigned char next = byte(i + k);
        if ((next & 0xC0) != 0x80) {
            return 0xFFFD;
        }
        value = (value << 6) | (next & 0x3F);
    }

    size = need + 1;
    return value;
}

void append(std::string& out, char32_t c) {
    if (c < 0x80) {
        out.push_back(static_cast<char>(c));
    } else if (c < 0x800) {
        out.push_back(static_cast<char>(0xC0 | (c >> 6)));
        out.push_back(static_cast<char>(0x80 | (c & 0x3F)));
    } else if (c < 0x10000) {
        out.push_back(static_cast<char>(0xE0 | (c >> 12)));
        out.push_back(static_cast<char>(0x80 | ((c >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (c & 0x3F)));
    } else {
        out.push_back(static_cast<char>(0xF0 | (c >> 18)));
        out.push_back(static_cast<char>(0x80 | ((c >> 12) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | ((c >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (c & 0x3F)));
    }
}

bool is_space(char32_t c) {
    return c == ' ' || c == '\t' || c == '\n' || c == '\v' || c == '\f' ||
           c == '\r' || c == 0x85 || c == 0xA0;
}

}  // namespace

std::optional<DmClassRules> DmProtocol::parse_rules(std::string_view word) {
    std::string text;
    text.reserve(word.size());
    for (const char c : word) {
        if (c == ' ' || c == '\t' || c == '\n' || c == '\r') {
            continue;
        }
        text.push_back(static_cast<char>(
            std::tolower(static_cast<unsigned char>(c))));
    }

    if (text == "dos") {
        return DmClassRules::Dos;
    }
    if (text == "balanced") {
        return DmClassRules::Balanced;
    }
    return std::nullopt;
}

bool DmProtocol::is_bad_char(char32_t c) {
    return c < 0x20 || (c >= 0x7F && c <= 0x9F) || c == 0x200E || c == 0x200F ||
           (c >= 0x2028 && c <= 0x202E) || (c >= 0x2066 && c <= 0x2069);
}

std::string DmProtocol::clean_text(std::string_view text, int max_length) {
    if (text.empty()) {
        return "";
    }

    const std::size_t limit = static_cast<std::size_t>(std::max(max_length, 0));
    // C# cuts the input to four times the cap first; cut on a code point
    // boundary (the text is UTF-8).
    const std::size_t cap = limit * 4;
    if (text.size() > cap) {
        std::size_t end = cap;
        while (end > 0 &&
               (static_cast<unsigned char>(text[end]) & 0xC0) == 0x80) {
            --end;
        }
        text = text.substr(0, end);
    }

    std::string filtered;
    filtered.reserve(text.size());
    std::size_t i = 0;
    while (i < text.size()) {
        std::size_t size = 0;
        const char32_t c = decode(text, i, size);
        if (!is_bad_char(c)) {
            append(filtered, c);
        }
        i += size;
    }

    // The ends trimmed.
    std::size_t begin = 0;
    std::size_t end = filtered.size();
    const auto trim_front = [&] {
        while (begin < end) {
            std::size_t size = 0;
            const char32_t c = decode(filtered, begin, size);
            if (!is_space(c)) {
                break;
            }
            begin += size;
        }
    };
    trim_front();
    while (end > begin) {
        // Find the start of the last code point.
        std::size_t at = end - 1;
        while (at > begin &&
               (static_cast<unsigned char>(filtered[at]) & 0xC0) == 0x80) {
            --at;
        }
        std::size_t size = 0;
        const char32_t c = decode(filtered, at, size);
        if (!is_space(c)) {
            break;
        }
        end = at;
    }

    std::string trimmed = filtered.substr(begin, end - begin);
    if (limit == 0) {
        return "";
    }

    // At most `limit` code points, cut on a code point boundary, its end
    // trimmed again.
    std::size_t count = 0;
    std::size_t cut = trimmed.size();
    std::size_t at = 0;
    while (at < trimmed.size() && count < limit) {
        std::size_t size = 0;
        decode(trimmed, at, size);
        at += size;
        ++count;
    }
    if (at < trimmed.size()) {
        cut = at;
    }

    std::size_t last = cut;
    while (last > 0) {
        std::size_t start = last - 1;
        while (start > 0 &&
               (static_cast<unsigned char>(trimmed[start]) & 0xC0) == 0x80) {
            --start;
        }
        std::size_t size = 0;
        const char32_t c = decode(trimmed, start, size);
        if (!is_space(c)) {
            break;
        }
        last = start;
    }

    return trimmed.substr(0, last);
}

bool DmProtocol::sane_pos(const Vec3& p) {
    return std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z) &&
           std::fabs(p.x) <= world_bound && std::fabs(p.y) <= world_bound &&
           std::fabs(p.z) <= world_bound;
}

std::array<std::uint8_t, 32> DmProtocol::password_key(
    std::string_view password) {
    const std::string text = std::string("SKYNET-DM-PASSWORD:") +
                             std::string(password);
    const retroeng::Sha256Digest digest =
        retroeng::sha256(text.data(), text.size());
    std::array<std::uint8_t, 32> key{};
    std::copy(std::begin(digest.bytes), std::end(digest.bytes), key.begin());
    return key;
}

std::array<std::uint8_t, 32> DmProtocol::password_proof(
    formats::ByteSpan key, formats::ByteSpan nonce) {
    constexpr std::size_t block = 64;
    std::array<std::uint8_t, block> inner{};
    std::array<std::uint8_t, block> outer{};

    // The key zero-padded to the block (a longer one hashed first).
    std::array<std::uint8_t, block> key_bytes{};
    if (key.size > block) {
        const retroeng::Sha256Digest digest =
            retroeng::sha256(key.data, key.size);
        std::copy(std::begin(digest.bytes), std::end(digest.bytes),
                  key_bytes.begin());
    } else {
        std::copy(key.begin(), key.end(), key_bytes.begin());
    }

    for (std::size_t i = 0; i < block; ++i) {
        inner[i] = static_cast<std::uint8_t>(key_bytes[i] ^ 0x36u);
        outer[i] = static_cast<std::uint8_t>(key_bytes[i] ^ 0x5Cu);
    }

    std::vector<std::uint8_t> first(inner.begin(), inner.end());
    first.insert(first.end(), nonce.begin(), nonce.end());
    const retroeng::Sha256Digest inside =
        retroeng::sha256(first.data(), first.size());

    std::vector<std::uint8_t> second(outer.begin(), outer.end());
    second.insert(second.end(), std::begin(inside.bytes),
                  std::end(inside.bytes));
    const retroeng::Sha256Digest finished =
        retroeng::sha256(second.data(), second.size());

    std::array<std::uint8_t, 32> proof{};
    std::copy(std::begin(finished.bytes), std::end(finished.bytes),
              proof.begin());
    return proof;
}

bool DmProtocol::proof_matches(formats::ByteSpan key, formats::ByteSpan nonce,
                               formats::ByteSpan proof) {
    if (proof.size != 32) {
        return false;
    }
    const std::array<std::uint8_t, 32> expected = password_proof(key, nonce);
    std::uint8_t difference = 0;
    for (std::size_t i = 0; i < expected.size(); ++i) {
        difference = static_cast<std::uint8_t>(difference |
                                               (expected[i] ^ proof[i]));
    }
    return difference == 0;
}

const std::array<DmProtocol::RateLimit, 10>& DmProtocol::limits() {
    // damage: the Godot port's 1500/s, 6000 burst on its 100-point bar, on
    // DOS's 1000-point one.
    static const std::array<RateLimit, 10> value{{
        {30, 15},     {20, 20},     {60, 60}, {300, 300}, {2, 4},
        {10, 10},     {4, 4},       {2, 3},   {15000, 60000}, {20, 30},
    }};
    return value;
}

// ---- encodings shared by both ends ----

namespace {

int clamped(int value, int low, int high) {
    return value < low ? low : (value > high ? high : value);
}

std::string map_name_of(int map) {
    char text[16];
    std::snprintf(text, sizeof(text), "MAP.%03d", map);
    return text;
}

}  // namespace

void DmProtocol::write_hello(retroeng::net::NetWriter& w, DmClass cls,
                             std::string_view name, int avatar) {
    w.begin(DmMsg::hello)
        .i32(version)
        .u8(static_cast<std::uint8_t>(cls))
        .str(clean_text(name, max_name_length), 64)
        .u8(DmAvatarTable::to_wire(DmAvatarTable::resolve(avatar, cls)));
}

void DmProtocol::write_settings(retroeng::net::NetWriter& w,
                                const DmSettings& s) {
    w.str(s.server_name, 256)
        .i32(s.map)
        .str(s.arena, 256)
        .i32(s.max_players)
        .i32(s.time_limit_minutes)
        .u8(static_cast<std::uint8_t>(s.goal))
        .i32(s.goal_limit)
        .boolean(s.cheats)
        .boolean(s.replenish)
        .i32(s.bots)
        .i32(s.bot_skill)
        .i32(s.scoring_kill)
        .i32(s.scoring_death)
        .i32(s.scoring_hit)
        .str(s.time_setting, 32)
        .u8(static_cast<std::uint8_t>(s.classes));

    const auto& keys = formats::NetLevelList::item_keys();
    w.u8(static_cast<std::uint8_t>(keys.size()));
    for (const char* key : keys) {
        int value = 0;
        if (const auto found = s.items.find(key); found != s.items.end()) {
            value = found->second;
        }
        w.u16(static_cast<std::uint16_t>(
            clamped(value, 0, std::numeric_limits<std::uint16_t>::max())));
    }
}

DmSettings DmProtocol::read_settings(retroeng::net::NetReader& r) {
    DmSettings s;
    s.server_name = r.str(256);
    s.map = r.i32();
    s.arena = r.str(256);
    s.max_players = r.i32();
    s.time_limit_minutes = r.i32();
    const int goal = static_cast<int>(r.u8());
    s.goal = static_cast<DmGoal>(
        std::min(goal, static_cast<int>(DmGoal::Time)));
    s.goal_limit = r.i32();
    s.cheats = r.boolean();
    s.replenish = r.boolean();
    s.bots = r.i32();
    s.bot_skill = r.i32();
    s.scoring_kill = r.i32();
    s.scoring_death = r.i32();
    s.scoring_hit = r.i32();
    s.time_setting = r.str(32);
    s.classes = r.u8() == static_cast<std::uint8_t>(DmClassRules::Dos)
                    ? DmClassRules::Dos
                    : DmClassRules::Balanced;
    const int n = r.u8();
    const auto& keys = formats::NetLevelList::item_keys();
    for (int i = 0; i < n; ++i) {
        const std::uint16_t value = r.u16();
        if (i < static_cast<int>(keys.size())) {
            s.items[keys[static_cast<std::size_t>(i)]] = value;
        }
    }
    return s;
}

void DmProtocol::write_welcome(retroeng::net::NetWriter& w, int id,
                               const DmSettings& settings,
                               const std::map<int, DmPlayer>& roster,
                               const std::map<int, DmPickup>& items,
                               double time_left, bool running,
                               const std::map<int, DmVehicle>& parked) {
    w.begin(DmMsg::welcome).i32(id);
    write_settings(w, settings);
    w.u16(static_cast<std::uint16_t>(roster.size()));
    for (const auto& [key, player] : roster) {
        (void)key;
        write_player(w, player);
    }

    w.u16(static_cast<std::uint16_t>(items.size()));
    for (const auto& [key, item] : items) {
        (void)key;
        write_pickup(w, item);
    }

    w.i32(static_cast<std::int32_t>(std::ceil(time_left))).boolean(running);
    w.u16(static_cast<std::uint16_t>(parked.size()));
    for (const auto& [key, vehicle] : parked) {
        (void)key;
        write_vehicle(w, vehicle);
    }
}

void DmProtocol::write_player(retroeng::net::NetWriter& w, const DmPlayer& p) {
    w.i32(p.id)
        .str(p.name, 64)
        .u8(static_cast<std::uint8_t>(p.cls))
        .boolean(p.bot)
        .i32(p.frags)
        .i32(p.deaths)
        .i32(p.points)
        .f32(p.health)
        .f32(p.armour)
        .boolean(p.alive)
        .vec3(p.position)
        .i32(p.weapon)
        .u8(DmAvatarTable::to_wire(p.avatar));
}

DmPlayer DmProtocol::read_player(retroeng::net::NetReader& r) {
    DmPlayer p;
    p.id = r.i32();
    p.name = clean_text(r.str(64), max_name_length);
    p.cls = static_cast<DmClass>(r.u8() & 1u);
    p.bot = r.boolean();
    p.frags = r.i32();
    p.deaths = r.i32();
    p.points = r.i32();
    p.health = r.f32();
    p.armour = r.f32();
    p.alive = r.boolean();
    p.position = r.vec3();
    p.weapon = r.i32();
    p.avatar = DmAvatarTable::from_wire(r.u8(), p.cls);
    return p;
}

void DmProtocol::write_vehicle(retroeng::net::NetWriter& w,
                               const DmVehicle& v) {
    w.i32(v.key)
        .u8(static_cast<std::uint8_t>(v.kind))
        .vec3(v.home)
        .f32(v.home_yaw)
        .vec3(v.position)
        .f32(v.yaw)
        .i32(v.driver)
        .f32(v.hull)
        .boolean(v.wrecked);
}

DmVehicle DmProtocol::read_vehicle(retroeng::net::NetReader& r) {
    DmVehicle v;
    v.key = r.i32();
    v.kind = static_cast<missions::VehicleMode>(clamped(r.u8(), 1, 2));
    v.home = r.vec3();
    v.home_yaw = r.f32();
    v.position = r.vec3();
    v.yaw = r.f32();
    v.driver = r.i32();
    v.hull = r.f32();
    v.wrecked = r.boolean();
    return v;
}

void DmProtocol::write_pickup(retroeng::net::NetWriter& w, const DmPickup& p) {
    w.i32(p.key).i32(p.sprite).vec3(p.position).boolean(p.taken).boolean(p.drop);
}

DmPickup DmProtocol::read_pickup(retroeng::net::NetReader& r) {
    DmPickup p;
    p.key = r.i32();
    p.sprite = r.i32();
    p.position = r.vec3();
    p.taken = r.boolean();
    p.drop = r.boolean();
    return p;
}

void DmProtocol::write_scores(retroeng::net::NetWriter& w,
                              const std::map<int, DmPlayer>& players) {
    w.u16(static_cast<std::uint16_t>(players.size()));
    for (const auto& [key, p] : players) {
        (void)key;
        w.i32(p.id).i32(p.frags).i32(p.deaths).i32(p.points);
    }
}

void DmProtocol::read_scores(retroeng::net::NetReader& r,
                             std::map<int, DmPlayer>& players) {
    const int n = r.u16();
    for (int i = 0; i < n; ++i) {
        const int id = r.i32();
        const int frags = r.i32();
        const int deaths = r.i32();
        const int points = r.i32();
        if (const auto found = players.find(id); found != players.end()) {
            found->second.frags = frags;
            found->second.deaths = deaths;
            found->second.points = points;
        }
    }
}

retroeng::net::master::ServerInfo DmProtocol::master_info(
    std::string_view game_id, const DmSettings& settings, int humans, int bots,
    bool password) {
    retroeng::net::master::ServerInfo info;
    info.game_id = std::string(game_id);
    info.protocol = version;
    info.name = clean_text(settings.server_name, max_server_name_length);
    info.map = map_name_of(settings.map);
    info.players = humans;
    info.max_players = settings.max_players;
    info.bots = bots;
    info.password = password;
    return info;
}

std::vector<std::uint8_t> DmProtocol::discovery_info(const DmSettings& settings,
                                                     int humans, int bots,
                                                     int port, bool password) {
    retroeng::net::NetWriter w;
    w.clear()
        .str(clean_text(settings.server_name, max_server_name_length), 200)
        .str(map_name_of(settings.map), 16)
        .u16(static_cast<std::uint16_t>(clamped(humans, 0, 999)))
        .u16(static_cast<std::uint16_t>(clamped(bots, 0, 999)))
        .u16(static_cast<std::uint16_t>(clamped(settings.max_players, 0, 999)))
        .u16(static_cast<std::uint16_t>(clamped(port, 0, 65535)))
        .u8(password ? 1 : 0);
    return w.to_array();
}

std::optional<DmProtocol::DiscoveryInfo> DmProtocol::read_discovery_info(
    retroeng::net::ByteSpan info) {
    try {
        retroeng::net::NetReader r(info);
        DiscoveryInfo out;
        out.name = clean_text(r.str(200), max_server_name_length);
        out.map = clean_text(r.str(16), 16);
        out.players = r.u16();
        out.bots = r.u16();
        out.max = r.u16();
        out.port = r.u16();
        out.password = !r.end() && (r.u8() & 1u) != 0;
        if (out.name.empty()) {
            out.name = "?";
        }
        return out;
    } catch (const retroeng::net::NetReadException&) {
        return std::nullopt;
    }
}

const std::vector<DmProtocol::ItemCategory>& DmProtocol::dos_items() {
    static const std::vector<ItemCategory> value{
        {"slugthrowers",
         {{29492, 25612}, {22938, 25736}, {6554, 25737}, {6554, 25600}}},
        {"lasers", {{52428, 25611}, {13108, 25609}}},
        {"plasmas", {{39322, 25729}, {19661, 25731}, {6554, 25613}}},
        {"launchers", {{52428, 25606}, {13108, 25733}}},
        {"bullets", {{26215, 25602}, {19661, 25601}, {19661, 25735}}},
        {"energy", {{39322, 27406}, {26215, 27405}}},
        {"grenades",
         {{26215, 25728},
          {13108, 25614},
          {9831, 25604},
          {6554, 25607},
          {6554, 25605},
          {3277, 25603}}},
        {"rockets", {{39322, 25734}, {26215, 25738}}},
        {"armor", {{26215, 27392}, {19661, 27393}, {13108, 27394}, {6554, 27395}}},
        {"health", {{26215, 27402}, {19661, 27401}, {13108, 27400}, {6554, 27399}}},
    };
    return value;
}

}  // namespace skynet::net
