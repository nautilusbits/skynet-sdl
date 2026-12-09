// Port of SkyNet.Game/Demos/NetDemo.cs.

#include "net/net_demo.h"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <ctime>
#include <limits>
#include <string>
#include <utility>

#include "retroeng/net/net_reader.h"
#include "formats/game_data.h"
#include "gameplay/demos/campaign_demo.h"
#include "net/dm_level.h"
#include "net/dm_protocol.h"

namespace skynet::net {

namespace {

constexpr float tau = 6.283185307179586476925286766559f;

std::string role_name(NetDemoRole role) {
    switch (role) {
        case NetDemoRole::Host:
            return "host";
        case NetDemoRole::Dedicated:
            return "dedicated";
        case NetDemoRole::Client:
            break;
    }
    return "client";
}

std::string goal_name(net::DmGoal goal) {
    switch (goal) {
        case net::DmGoal::Points:
            return "points";
        case net::DmGoal::Lives:
            return "lives";
        case net::DmGoal::Time:
            return "time";
        case net::DmGoal::Kills:
            break;
    }
    return "kills";
}

/// A double as the C# invariant ToString prints it (the shortest round trip).
std::string format_double(double value) {
    char buffer[64];
    const std::to_chars_result result =
        std::to_chars(buffer, buffer + sizeof(buffer), value);
    return std::string(buffer, result.ptr);
}

std::string utc_now() {
    const std::time_t now = std::time(nullptr);
    std::tm utc{};
#ifdef _WIN32
    // MSVC and MinGW's C11 gmtime_s share this argument order; gmtime_r is
    // POSIX, which Windows does not declare.
    gmtime_s(&utc, &now);
#else
    gmtime_r(&now, &utc);
#endif
    char text[32];
    std::strftime(text, sizeof(text), "%Y-%m-%dT%H:%M:%SZ", &utc);
    return text;
}

/// NumberStyles.Integer: leading and trailing white, an optional sign, digits.
std::optional<int> parse_int(std::string_view text) {
    std::size_t i = 0;
    while (i < text.size() &&
           (text[i] == ' ' || text[i] == '\t' || text[i] == '\n' ||
            text[i] == '\r' || text[i] == '\f' || text[i] == '\v')) {
        ++i;
    }

    bool negative = false;
    if (i < text.size() && (text[i] == '+' || text[i] == '-')) {
        negative = text[i] == '-';
        ++i;
    }

    const std::size_t digits = i;
    long long value = 0;
    while (i < text.size() && text[i] >= '0' && text[i] <= '9') {
        value = value * 10 + (text[i] - '0');
        if (value > static_cast<long long>(std::numeric_limits<int>::max()) + 1) {
            return std::nullopt;
        }
        ++i;
    }
    if (i == digits) {
        return std::nullopt;
    }

    while (i < text.size() &&
           (text[i] == ' ' || text[i] == '\t' || text[i] == '\n' ||
            text[i] == '\r' || text[i] == '\f' || text[i] == '\v')) {
        ++i;
    }
    if (i != text.size()) {
        return std::nullopt;
    }

    if (negative) {
        value = -value;
    }
    if (value < std::numeric_limits<int>::min() ||
        value > std::numeric_limits<int>::max()) {
        return std::nullopt;
    }
    return static_cast<int>(value);
}

std::int64_t rounded_milliseconds(double seconds) {
    return static_cast<std::int64_t>(std::nearbyint(seconds * 1000.0));
}

float lerp_angle(float a, float b, float t) {
    const float d = std::remainder(b - a, tau);
    return a + d * t;
}

}  // namespace

// ---- NetDemoLocal -----------------------------------------------------------

std::vector<std::uint8_t> NetDemoLocal::write_pose(
    retroeng::net::NetWriter& w, const retroeng::Vec3& feet, float yaw,
    float pitch, float eye, int flags, float car_yaw, int weapon) {
    return w.begin(pose)
        .vec3(feet)
        .f32(yaw)
        .f32(pitch)
        .f32(eye)
        .i32(flags)
        .f32(car_yaw)
        .i32(weapon)
        .to_array();
}

std::vector<std::uint8_t> NetDemoLocal::write_fire(
    retroeng::net::NetWriter& w, int weapon, const retroeng::Vec3& from,
    const retroeng::Vec3& dir) {
    return w.begin(fire).i32(weapon).vec3(from).vec3(dir).to_array();
}

std::vector<std::uint8_t> NetDemoLocal::write_hit(retroeng::net::NetWriter& w,
                                                  int victim, float points,
                                                  int weapon) {
    return w.begin(hit).i32(victim).f32(points).i32(weapon).to_array();
}

std::vector<std::uint8_t> NetDemoLocal::write_state(
    retroeng::net::NetWriter& w, bool spawned, float health, float armour,
    bool dead, std::string_view round_over) {
    return w.begin(state)
        .boolean(spawned)
        .f32(health)
        .f32(armour)
        .boolean(dead)
        .str(round_over, 256)
        .to_array();
}

// ---- NetDemoPose ------------------------------------------------------------

NetDemoPose NetDemoPose::read(std::int64_t time,
                              const std::vector<std::uint8_t>& data) {
    if (data.empty()) {
        throw retroeng::net::NetReadException("an empty local record");
    }

    retroeng::net::NetReader r(data.data() + 1, data.size() - 1);
    NetDemoPose pose;
    pose.time = time;
    pose.feet = r.vec3();
    pose.yaw = r.f32();
    pose.pitch = r.f32();
    pose.eye = r.f32();
    pose.flags = r.i32();
    pose.car_yaw = r.f32();
    pose.weapon = r.i32();
    return pose;
}

// ---- NetDemo ----------------------------------------------------------------

retroeng::NetDemoData NetDemo::create(const formats::GameData* data,
                                      NetDemoRole role, int local_id,
                                      std::string_view local_name,
                                      const net::DmSettings& settings) {
    retroeng::NetDemoData d;
    d.set_field(key_game, data != nullptr
                              ? demos::CampaignDemo::game_name(data->game())
                              : "SkyNet");
    d.set_field(key_build, demos::CampaignDemo::build());
    if (data != nullptr) {
        d.set_field(key_data, demos::CampaignDemo::data_fingerprint(*data));
    }

    d.set_field(key_protocol, std::to_string(net::DmProtocol::version));
    d.set_field(key_role, role_name(role));
    d.set_field(key_local_id, std::to_string(local_id));
    d.set_field(key_local_name, std::string(local_name));
    set_rules(d, settings);
    d.set_field(key_keyframes, format_double(keyframe_seconds));
    d.set_field(key_recorded, utc_now());
    return d;
}

void NetDemo::set_rules(retroeng::NetDemoData& d,
                        const net::DmSettings& settings) {
    d.set_field(key_server, settings.server_name);
    d.set_field(key_map, std::to_string(settings.map));
    d.set_field(key_arena, settings.arena);
    d.set_field(key_goal, goal_name(settings.goal));
    d.set_field(key_goal_limit, std::to_string(settings.goal_limit));
    d.set_field(key_time, std::to_string(settings.time_limit_minutes));

    std::string classes = net::DmProtocol::rules_name(settings.classes);
    std::transform(classes.begin(), classes.end(), classes.begin(),
                   [](unsigned char c) {
                       return static_cast<char>(std::tolower(c));
                   });
    d.set_field(key_classes, classes);
    d.set_field(key_cheats, settings.cheats ? "on" : "off");
    d.set_field(key_bots, std::to_string(settings.bots));
    d.set_field(key_bot_skill, std::to_string(settings.bot_skill));
    d.set_field(key_replenish, settings.replenish ? "on" : "off");
}

std::optional<std::string> NetDemo::refusal(
    const retroeng::NetDemoData& d, const formats::GameData* data,
    std::vector<std::string>& warnings) {
    const std::optional<std::string> protocol = d.field(key_protocol);
    const std::string version = std::to_string(net::DmProtocol::version);
    if (!protocol || *protocol != version) {
        return "the demo was recorded with network protocol " +
               (protocol ? *protocol : std::string("?")) +
               "; this build plays network protocol " + version + " only";
    }

    if (data != nullptr) {
        if (const std::optional<std::string> game = d.field(key_game)) {
            const std::string this_game =
                demos::CampaignDemo::game_name(data->game());
            if (*game != this_game) {
                return "the demo is of " + *game + ", this game is " +
                       this_game;
            }
        }
    }

    if (d.keyframe_at(0) < 0) {
        return "the demo has no keyframe to start from";
    }

    if (const std::optional<std::string> build = d.field(key_build)) {
        if (*build != demos::CampaignDemo::build()) {
            warnings.push_back("recorded by build " + *build + ", this is " +
                               demos::CampaignDemo::build());
        }
    }

    if (data != nullptr) {
        if (const std::optional<std::string> fingerprint = d.field(key_data)) {
            if (*fingerprint != demos::CampaignDemo::data_fingerprint(*data)) {
                warnings.push_back("recorded on other game data");
            }
        }
    }

    return std::nullopt;
}

int NetDemo::local_id(const retroeng::NetDemoData& d) {
    const std::optional<std::string> text = d.field(key_local_id);
    if (!text) {
        return 0;
    }
    const std::optional<int> id = parse_int(*text);
    return id ? *id : 0;
}

std::vector<std::uint8_t> NetDemo::keyframe(
    int local_id, const net::DmSettings& settings,
    const std::map<int, net::DmPlayer>& players,
    const std::map<int, net::DmPickup>& pickups, double time_left,
    bool running, const std::map<int, net::DmVehicle>& vehicles,
    const std::function<NetDemoPlayerPose(const net::DmPlayer&)>& pose_of,
    const net::LevelUpdate* overlay,
    const std::optional<std::string>& round_over,
    const std::vector<std::uint8_t>* local_state,
    const std::vector<std::uint8_t>* local_pose) {
    retroeng::net::NetWriter w(1024);
    std::vector<retroeng::NetDemoPart> entries;

    net::DmProtocol::write_welcome(w, local_id, settings, players, pickups,
                                   time_left, running, vehicles);
    entries.push_back(
        retroeng::NetDemoPart{retroeng::NetDemoKind::Message, w.to_array()});

    for (const auto& [id, player] : players) {
        (void)id;
        if (player.id == local_id || !player.alive) {
            continue;
        }

        const NetDemoPlayerPose pose = pose_of(player);
        entries.push_back(retroeng::NetDemoPart{
            retroeng::NetDemoKind::Message,
            w.begin(net::DmMsg::pose_of)
                .i32(player.id)
                .vec3(pose.feet)
                .f32(pose.yaw)
                .f32(pose.pitch)
                .i32(pose.flags)
                .f32(pose.car_yaw)
                .to_array()});
    }

    if (overlay != nullptr) {
        net::LevelUpdate copy = *overlay;
        copy.reset = true;
        copy.whole = true;
        copy.fired.clear();
        copy.write(w);
        entries.push_back(
            retroeng::NetDemoPart{retroeng::NetDemoKind::Message, w.to_array()});
    }

    for (const auto& [key, vehicle] : vehicles) {
        (void)key;
        if (vehicle.driver != local_id || local_id == 0) {
            continue;
        }

        w.begin(net::DmMsg::vehicle_state)
            .u8(static_cast<std::uint8_t>(net::DmVehicleEvent::Changed));
        net::DmProtocol::write_vehicle(w, vehicle);
        entries.push_back(
            retroeng::NetDemoPart{retroeng::NetDemoKind::Message,
                                  w.to_array()});
    }

    if (!running) {
        w.begin(net::DmMsg::match_over)
            .str(round_over ? *round_over : std::string(), 256);
        net::DmProtocol::write_scores(w, players);
        entries.push_back(
            retroeng::NetDemoPart{retroeng::NetDemoKind::Message, w.to_array()});
    }

    if (local_state != nullptr) {
        entries.push_back(
            retroeng::NetDemoPart{retroeng::NetDemoKind::Local, *local_state});
    }

    if (local_pose != nullptr) {
        entries.push_back(
            retroeng::NetDemoPart{retroeng::NetDemoKind::Local, *local_pose});
    }

    return retroeng::NetDemoFile::pack(entries);
}

// ---- NetDemoRecorder --------------------------------------------------------

NetDemoRecorder::NetDemoRecorder(retroeng::NetDemoData& demo, std::string path)
    : demo(demo), path(std::move(path)) {}

bool NetDemoRecorder::started() const { return has_start_; }

bool NetDemoRecorder::keyframe_due() const {
    return !started() ||
           seconds() + 0.1 >= keys_ * NetDemo::keyframe_seconds;
}

bool NetDemoRecorder::pose_due() const {
    return started() && clock - last_pose_ >= 1.0 / NetDemo::pose_hz - 1e-6;
}

double NetDemoRecorder::seconds() const {
    return started() ? clock - start_ : 0.0;
}

std::int64_t NetDemoRecorder::now() const {
    return rounded_milliseconds(clock - start_);
}

void NetDemoRecorder::keyframe(const std::vector<std::uint8_t>& packed) {
    if (!started()) {
        start_ = clock;
        has_start_ = true;
    }

    ++keys_;
    demo.entries.push_back(retroeng::NetDemoEntry{
        now(), retroeng::NetDemoKind::Keyframe, packed});
}

void NetDemoRecorder::message(const std::uint8_t* data, std::size_t size) {
    if (started() && size > 0 && data[0] != net::DmMsg::challenge) {
        demo.entries.push_back(retroeng::NetDemoEntry{
            now(), retroeng::NetDemoKind::Message,
            std::vector<std::uint8_t>(data, data + size)});
    }
}

void NetDemoRecorder::local(const std::vector<std::uint8_t>& data) {
    if (!started()) {
        return;
    }

    if (!data.empty() && data[0] == NetDemoLocal::pose) {
        last_pose_ = clock;
    }

    demo.entries.push_back(
        retroeng::NetDemoEntry{now(), retroeng::NetDemoKind::Local, data});
}

std::string NetDemoRecorder::save() {
    retroeng::NetDemoFile::write(path, demo);
    return path;
}

// ---- NetDemoPlayer ----------------------------------------------------------

NetDemoPlayer::NetDemoPlayer(
    std::shared_ptr<const retroeng::NetDemoData> demo)
    : demo(std::move(demo)) {
    keyframes_ = this->demo->keyframes();
    for (std::size_t i = 0; i < this->demo->entries.size(); ++i) {
        const retroeng::NetDemoEntry& e = this->demo->entries[i];
        if (e.kind == retroeng::NetDemoKind::Local && !e.data.empty() &&
            e.data[0] == NetDemoLocal::pose) {
            poses_.push_back(static_cast<int>(i));
        }
    }

    local_id = NetDemo::local_id(*this->demo);
    seek(0.0);
}

double NetDemoPlayer::length() const {
    return static_cast<double>(demo->length()) / 1000.0;
}

bool NetDemoPlayer::done() const {
    return next_ >= demo->entries.size();
}

std::vector<double> NetDemoPlayer::keyframe_times() const {
    std::vector<double> times;
    times.reserve(keyframes_.size());
    for (int index : keyframes_) {
        times.push_back(
            static_cast<double>(demo->entries[static_cast<std::size_t>(index)]
                                    .time) /
            1000.0);
    }
    return times;
}

void NetDemoPlayer::advance(double seconds) {
    time += std::max(0.0, seconds);
    const std::int64_t now = rounded_milliseconds(time);
    while (next_ < demo->entries.size() &&
           demo->entries[next_].time <= now) {
        const retroeng::NetDemoEntry& e = demo->entries[next_++];
        switch (e.kind) {
            case retroeng::NetDemoKind::Message:
                transport.enqueue(retroeng::net::ByteSpan{
                    e.data.data(), e.data.size()});
                break;
            case retroeng::NetDemoKind::Local:
                due_local.push_back(e.data);
                break;
            case retroeng::NetDemoKind::Keyframe:
                // A keyframe in the stream is skipped: the state it holds came
                // with the stream.
                break;
        }
    }
}

double NetDemoPlayer::seek(double seconds) {
    const int at = demo->keyframe_at(
        rounded_milliseconds(std::max(0.0, seconds)));
    if (at < 0) {
        next_ = demo->entries.size();
        return time;
    }

    const retroeng::NetDemoEntry& key =
        demo->entries[static_cast<std::size_t>(at)];
    due_local.clear();
    for (const retroeng::NetDemoPart& part :
         retroeng::NetDemoFile::unpack(key.data)) {
        if (part.kind == retroeng::NetDemoKind::Message) {
            transport.enqueue(
                retroeng::net::ByteSpan{part.data.data(), part.data.size()});
        } else {
            due_local.push_back(part.data);
        }
    }

    next_ = static_cast<std::size_t>(at) + 1;
    time = static_cast<double>(key.time) / 1000.0;
    seeked = true;
    return time;
}

std::optional<NetDemoPose> NetDemoPlayer::pose_at(double seconds) const {
    const std::int64_t now = rounded_milliseconds(seconds);
    int lo = 0;
    int hi = static_cast<int>(poses_.size()) - 1;
    int found = -1;
    while (lo <= hi) {
        const int mid = (lo + hi) / 2;
        if (demo->entries[static_cast<std::size_t>(poses_[mid])].time <= now) {
            found = mid;
            lo = mid + 1;
        } else {
            hi = mid - 1;
        }
    }

    if (found < 0) {
        return std::nullopt;
    }

    const retroeng::NetDemoEntry& first =
        demo->entries[static_cast<std::size_t>(poses_[found])];
    const NetDemoPose a = NetDemoPose::read(first.time, first.data);
    if (static_cast<std::size_t>(found + 1) >= poses_.size()) {
        return a;
    }

    const retroeng::NetDemoEntry& second =
        demo->entries[static_cast<std::size_t>(poses_[found + 1])];
    const NetDemoPose b = NetDemoPose::read(second.time, second.data);
    const std::int64_t span = b.time - a.time;
    // A respawn or a teleport is a jump, not a glide; and samples far apart
    // are held.
    if (span <= 0 || span > 250 ||
        retroeng::distance(a.feet, b.feet) > 400.0f) {
        return a;
    }

    float t = static_cast<float>(
        (seconds * 1000.0 - static_cast<double>(a.time)) /
        static_cast<double>(span));
    t = std::clamp(t, 0.0f, 1.0f);

    NetDemoPose pose = a;
    pose.feet = retroeng::lerp(a.feet, b.feet, t);
    pose.yaw = lerp_angle(a.yaw, b.yaw, t);
    pose.pitch = a.pitch + (b.pitch - a.pitch) * t;
    pose.eye = a.eye + (b.eye - a.eye) * t;
    pose.car_yaw = lerp_angle(a.car_yaw, b.car_yaw, t);
    return pose;
}

}  // namespace skynet::net
