// Port of SkyNet.Game/Demos/CampaignDemo.cs.

#include "gameplay/demos/campaign_demo.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdio>
#include <ctime>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "retroeng/core/command_registry.h"
#include "retroeng/core/file_io.h"
#include "retroeng/core/state_hash.h"
#include "formats/game_data.h"
#include "gameplay/campaign/campaign_controls.h"
#include "gameplay/campaign/game_session.h"
#include "assets/missions/mission_table.h"
#include "gameplay/campaign/save_game.h"
#include "gameplay/demos/session_hash.h"
#include "gameplay/campaign/session_commands.h"
#include "gameplay/enemies/difficulty.h"
#include "gameplay/enemies/robot_ai.h"
#include "storage/user_folder.h"
#include "assets/mods/mod_content.h"
#include "gameplay/weapons/inventory.h"
#include "gameplay/weapons/weapon_system.h"

namespace skynet::demos {

namespace {

std::string lower_invariant(std::string text) {
    for (char& c : text) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return text;
}

std::string upper_invariant(std::string text) {
    for (char& c : text) {
        c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    }
    return text;
}

std::string hex16(std::uint64_t value) {
    char text[32];
    std::snprintf(text, sizeof(text), "%016llx",
                  static_cast<unsigned long long>(value));
    return text;
}

std::string difficulty_name(enemies::DifficultyLevel level) {
    switch (level) {
        case enemies::DifficultyLevel::Low:
            return "Low";
        case enemies::DifficultyLevel::Medium:
            return "Medium";
        case enemies::DifficultyLevel::High:
            return "High";
    }
    return "Medium";
}

std::optional<enemies::DifficultyLevel> parse_difficulty(
    const std::string& text) {
    if (text == "Low") {
        return enemies::DifficultyLevel::Low;
    }
    if (text == "Medium") {
        return enemies::DifficultyLevel::Medium;
    }
    if (text == "High") {
        return enemies::DifficultyLevel::High;
    }
    return std::nullopt;
}

/// The C# Path.IsPathRooted: a leading separator, or a drive letter.
bool is_rooted(const std::string& path) {
    if (path.empty()) {
        return false;
    }
    if (path[0] == '/' || path[0] == '\\') {
        return true;
    }
    return path.size() >= 2 && std::isalpha(static_cast<unsigned char>(path[0])) &&
           path[1] == ':';
}

/// C# Path.HasExtension: a '.' after the last separator, with a character
/// after it.
bool has_extension(const std::string& path) {
    const std::size_t separator = path.find_last_of("/\\");
    const std::size_t dot = path.find_last_of('.');
    return dot != std::string::npos && dot + 1 < path.size() &&
           (separator == std::string::npos || dot > separator);
}

bool ends_with_extension(const std::string& name) {
    const std::string extension = CampaignDemo::extension;
    if (name.size() < extension.size()) {
        return false;
    }
    return lower_invariant(name.substr(name.size() - extension.size())) ==
           lower_invariant(extension);
}

std::string recorded_now() {
    const std::time_t now = std::time(nullptr);
    std::tm utc{};
#ifdef _WIN32
    // MSVC and MinGW's C11 gmtime_s share this argument order; gmtime_r is
    // POSIX, which Windows does not declare.
    gmtime_s(&utc, &now);
#else
    gmtime_r(&now, &utc);
#endif
    char text[40];
    std::strftime(text, sizeof(text), "%Y-%m-%d %H:%M:%SZ", &utc);
    return text;
}

std::vector<std::uint8_t> read_bytes(const std::string& path) {
    const auto handle = retroeng::FileHandle::open_read(path);
    std::vector<std::uint8_t> bytes(
        static_cast<std::size_t>(handle->size()));
    if (!bytes.empty()) {
        handle->read_at(0, bytes.data(), bytes.size());
    }
    return bytes;
}

}  // namespace

std::string CampaignDemo::default_folder() {
    return retroeng::path_join(storage::user_folder(), folder_name);
}

std::string CampaignDemo::path_of(const std::string& name,
                                  std::optional<std::string> folder) {
    if (name.find('/') != std::string::npos ||
        name.find('\\') != std::string::npos || is_rooted(name)) {
        return has_extension(name) ? name : name + extension;
    }

    const std::string file = ends_with_extension(name) ? name : name + extension;
    return retroeng::path_join(folder.value_or(default_folder()), file);
}

const std::string& CampaignDemo::build() {
    // Directory.Build.props' Version. The C# assembly's informational version
    // can carry a commit suffix; a demo recorded by it warns here, which is
    // what the header is for.
    static const std::string value = "0.33.0";
    return value;
}

const std::set<std::string>& CampaignDemo::recorded_commands() {
    static const std::set<std::string> names = [] {
        retroeng::commands::CommandRegistry registry;
        campaign::SessionCommands::register_commands(
            registry, []() -> campaign::GameSession& {
                throw std::logic_error("no session");
            });
        std::set<std::string> result;
        for (const retroeng::commands::Command& command : registry.commands()) {
            result.insert(lower_invariant(command.name));
        }
        // Those that only print.
        for (const char* read_only :
             {"cheats", "maps", "pos", "whoami", "enemies", "objectives"}) {
            result.erase(read_only);
        }
        return result;
    }();
    return names;
}

// ---------------------------------------------------------------- the header

std::string robot_ai_name(enemies::RobotAi ai) {
    return ai == enemies::RobotAi::Improved ? "Improved" : "Classic";
}

retroeng::DemoData CampaignDemo::create(
    campaign::GameSession& session, const campaign::CampaignControls& controls,
    enemies::DifficultyLevel difficulty, const std::string& mods_directory,
    bool baked) {
    retroeng::DemoData demo;
    demo.actions = controls.names();
    const auto& components = SessionHash::components();
    demo.hash_names.assign(components.begin(), components.end());
    const auto& probes = SessionHash::probe_names();
    demo.probe_names.assign(probes.begin(), probes.end());
    demo.hash_interval = 1;

    demo.set_field(key_game, game_name(session.data().game()));
    demo.set_field(key_build, build());
    demo.set_field(key_data, data_fingerprint(session.data()));
    demo.set_field(key_difficulty, difficulty_name(difficulty));
    demo.set_field(key_robot_ai, robot_ai_name(session.robot_ai()));
    demo.set_field(key_full_pickups,
                   std::string(campaign::full_pickups_name(
                       session.full_pickups)));
    demo.set_field(key_mods,
                   mods_field(mods_directory, mods::ModContent::tables_from()));
    demo.set_field(key_blocks, baked ? "baked" : "raw");
    demo.set_field(key_tick_rate,
                   std::to_string(campaign::GameSession::ticks_per_second));
    demo.set_field(key_recorded, recorded_now());
    return demo;
}

void CampaignDemo::set_mission_start(retroeng::DemoData& demo,
                                     campaign::GameSession& session,
                                     int mission, std::optional<int> map) {
    demo.set_field(key_start, "mission");
    demo.set_field(key_mission, std::to_string(mission));
    int map_field = 0;
    if (map) {
        map_field = *map;
    } else if (const std::optional<missions::Mission> start =
                   session.table().by_number(mission)) {
        map_field = start->start_map;
    }
    demo.set_field(key_map, std::to_string(map_field));
    demo.set_field(key_seed, hex16(session.random().state()));

    retroeng::DemoWriter writer;
    writer.i32(mission);
    writer.i32(map.value_or(-1));
    const weapons::InventoryState kit = session.weapons().inventory().save();
    writer.i32(static_cast<std::int32_t>(kit.owned.size()));
    for (bool owned : kit.owned) {
        writer.u8(static_cast<std::uint8_t>(owned ? 1 : 0));
    }
    writer.i32(static_cast<std::int32_t>(kit.pools.size()));
    for (int pool : kit.pools) {
        writer.i32(pool);
    }
    writer.i32(kit.primary);
    writer.i32(kit.thrown);
    demo.start = writer.data();
}

void CampaignDemo::set_save_start(retroeng::DemoData& demo,
                                  const campaign::SaveGame& save) {
    demo.set_field(key_start, "save");
    demo.set_field(key_mission, std::to_string(save.mission));
    demo.set_field(key_map, std::to_string(save.map));
    demo.set_field(key_seed, hex16(save.random_state.value_or(0)));
    demo.start = campaign::SaveFile::write(save);
}

DemoStartKind CampaignDemo::start_kind(const retroeng::DemoData& demo) {
    const std::string start = demo.field(key_start).value_or("");
    if (start == "mission") {
        return DemoStartKind::Mission;
    }
    if (start == "save") {
        return DemoStartKind::Save;
    }
    throw retroeng::DemoFormatException("unknown start '" + start + "'");
}

enemies::DifficultyLevel CampaignDemo::difficulty_of(
    const retroeng::DemoData& demo) {
    if (const std::optional<std::string> text = demo.field(key_difficulty)) {
        if (const std::optional<enemies::DifficultyLevel> level =
                parse_difficulty(*text)) {
            return *level;
        }
    }
    return enemies::DifficultyLevel::Medium;
}

enemies::RobotAi CampaignDemo::robot_ai_of(const retroeng::DemoData& demo) {
    if (const std::optional<std::string> text = demo.field(key_robot_ai)) {
        enemies::RobotAi ai = enemies::RobotAi::Classic;
        if (enemies::parse_robot_ai(*text, ai)) {
            return ai;
        }
    }
    // A demo from before the setting.
    return enemies::RobotAi::Classic;
}

campaign::FullPickups CampaignDemo::full_pickups_of(
    const retroeng::DemoData& demo) {
    campaign::FullPickups rule = campaign::FullPickups::Take;
    if (const std::optional<std::string> text = demo.field(key_full_pickups)) {
        campaign::parse_full_pickups(*text, rule);
    }
    return rule;
}

std::optional<std::string> CampaignDemo::refusal(
    const retroeng::DemoData& demo, const formats::GameData& data,
    const std::string& mods_directory, bool baked,
    std::vector<std::string>& warnings) {
    const std::string game = demo.field(key_game).value_or("");
    if (game != game_name(data.game())) {
        return "the demo is of " + game + ", the data is " +
               game_name(data.game());
    }

    const std::string rate = demo.field(key_tick_rate).value_or("");
    const std::string here =
        std::to_string(campaign::GameSession::ticks_per_second);
    if (rate != here) {
        return "the demo ticks at " + rate + " a second, this build at " + here;
    }

    try {
        (void)start_kind(demo);
    } catch (const retroeng::DemoFormatException& error) {
        return error.what();
    }

    if (demo.field(key_build).value_or("") != build()) {
        warnings.push_back("recorded by build " +
                           demo.field(key_build).value_or("") + ", this is " +
                           build());
    }

    if (demo.field(key_data).value_or("") != data_fingerprint(data)) {
        warnings.push_back("recorded on other game data");
    }

    const std::string mods_now =
        mods_field(mods_directory, mods::ModContent::tables_from());
    if (demo.field(key_mods).value_or("") != mods_now) {
        warnings.push_back("recorded with mods [" +
                           demo.field(key_mods).value_or("") + "], now [" +
                           mods_now + "]");
    }

    const std::string blocks_now = baked ? "baked" : "raw";
    if (demo.field(key_blocks).value_or("") != blocks_now) {
        warnings.push_back("recorded with " +
                           demo.field(key_blocks).value_or("") +
                           " map collision, now " + blocks_now);
    }

    return std::nullopt;
}

void CampaignDemo::begin(campaign::GameSession& session,
                         const retroeng::DemoData& demo) {
    session.set_difficulty(
        enemies::Difficulty::of(difficulty_of(demo)));
    session.set_robot_ai(robot_ai_of(demo));
    session.full_pickups = full_pickups_of(demo);
    if (start_kind(demo) == DemoStartKind::Save) {
        session.load(campaign::SaveFile::read(demo.start));
        return;
    }

    retroeng::DemoReader reader(demo.start);
    const int mission = reader.i32();
    const int map = reader.i32();
    const int owned_count = reader.i32();
    // A count past the bytes left is a corrupt start, not a huge allocation.
    if (owned_count < 0 ||
        static_cast<std::size_t>(owned_count) > reader.remaining()) {
        throw retroeng::DemoFormatException("bad start kit");
    }
    std::vector<bool> owned(static_cast<std::size_t>(owned_count));
    for (int i = 0; i < owned_count; ++i) {
        owned[static_cast<std::size_t>(i)] = reader.u8() != 0;
    }
    const int pool_count = reader.i32();
    if (pool_count < 0 ||
        static_cast<std::size_t>(pool_count) > reader.remaining() / 4) {
        throw retroeng::DemoFormatException("bad start kit");
    }
    std::vector<int> pools(static_cast<std::size_t>(pool_count));
    for (int i = 0; i < pool_count; ++i) {
        pools[static_cast<std::size_t>(i)] = reader.i32();
    }
    weapons::InventoryState kit;
    kit.owned = std::move(owned);
    kit.pools = std::move(pools);
    kit.primary = reader.i32();
    kit.thrown = reader.i32();
    session.weapons().inventory().restore(kit);

    std::uint64_t seed = 1;
    const std::string seed_text = demo.field(key_seed).value_or("1");
    try {
        seed = std::stoull(seed_text, nullptr, 16);
    } catch (const std::exception&) {
        throw retroeng::DemoFormatException("bad seed '" + seed_text + "'");
    }
    session.random().set_state(seed);

    if (const std::optional<missions::Mission> found =
            session.table().by_number(mission)) {
        session.start_mission(*found,
                              map >= 0 ? std::optional<int>(map) : std::nullopt);
    } else {
        session.start_at(map);
    }
}

void CampaignDemo::apply(campaign::GameSession& session,
                         const std::string& text,
                         retroeng::commands::CommandRegistry& commands) {
    if (text == restart_event) {
        session.restart_mission();
        return;
    }

    const std::string prefix = std::string(difficulty_event) + " ";
    if (text.compare(0, prefix.size(), prefix) == 0) {
        if (const std::optional<enemies::DifficultyLevel> level =
                parse_difficulty(text.substr(prefix.size()))) {
            session.set_difficulty(enemies::Difficulty::of(*level));
            return;
        }
    }

    const std::string ai_prefix = std::string(robot_ai_event) + " ";
    if (text.compare(0, ai_prefix.size(), ai_prefix) == 0) {
        enemies::RobotAi ai = enemies::RobotAi::Classic;
        if (enemies::parse_robot_ai(text.substr(ai_prefix.size()), ai)) {
            session.set_robot_ai(ai);
            return;
        }
    }

    const std::string pickups_prefix = std::string(full_pickups_event) + " ";
    if (text.compare(0, pickups_prefix.size(), pickups_prefix) == 0) {
        campaign::FullPickups rule = campaign::FullPickups::Take;
        if (campaign::parse_full_pickups(text.substr(pickups_prefix.size()),
                                         rule)) {
            session.full_pickups = rule;
            return;
        }
    }

    commands.run(text);
}

std::string CampaignDemo::line(const std::vector<std::string>& words) {
    std::string result;
    for (std::size_t i = 0; i < words.size(); ++i) {
        if (i > 0) {
            result += ' ';
        }
        const std::string& word = words[i];
        bool quote = word.empty();
        for (char c : word) {
            if (std::isspace(static_cast<unsigned char>(c)) || c == ';' ||
                c == '"') {
                quote = true;
                break;
            }
        }
        if (!quote) {
            result += word;
            continue;
        }
        result += '"';
        for (char c : word) {
            if (c != '"') {
                result += c;
            }
        }
        result += '"';
    }
    return result;
}

// ---------------------------------------------------------------- fingerprints

std::string CampaignDemo::data_fingerprint(const formats::GameData& data) {
    retroeng::StateHash hash;
    try {
        std::vector<std::string> files = retroeng::list_files(data.dir());
        std::sort(files.begin(), files.end(),
                  [](const std::string& a, const std::string& b) {
                      return upper_invariant(retroeng::path_file_name(a)) <
                             upper_invariant(retroeng::path_file_name(b));
                  });
        for (const std::string& file : files) {
            for (char c : upper_invariant(retroeng::path_file_name(file))) {
                hash.add(static_cast<int>(static_cast<unsigned char>(c)));
            }
            hash.add(retroeng::file_size(file));
        }
    } catch (const std::exception&) {
        return "?";
    }

    return hex16(hash.value());
}

std::string CampaignDemo::mods_field(const std::string& mods_directory,
                                     const std::vector<std::string>& mods) {
    std::string result;
    for (std::size_t i = 0; i < mods.size(); ++i) {
        if (i > 0) {
            result += ';';
        }
        result += mods[i] + "=" + mod_hash(mods_directory, mods[i]);
    }
    return result;
}

std::string CampaignDemo::mod_hash(const std::string& mods_directory,
                                   const std::string& name) {
    retroeng::StateHash hash;
    try {
        const std::string dir = retroeng::path_join(mods_directory, name);
        const std::string zip = dir + ".zip";
        if (retroeng::directory_exists(dir)) {
            std::vector<std::string> files =
                retroeng::list_files_recursive(dir);
            std::sort(files.begin(), files.end());
            for (const std::string& file : files) {
                std::string rel = retroeng::relative_path(
                    retroeng::full_path(dir), retroeng::full_path(file));
                std::replace(rel.begin(), rel.end(), '\\', '/');
                for (char c : rel) {
                    hash.add(static_cast<int>(static_cast<unsigned char>(c)));
                }

                hash.add(retroeng::file_size(file));
                const std::string lower = lower_invariant(rel);
                if (lower.compare(0, 7, "tables/") == 0 ||
                    lower.compare(0, 9, "missions/") == 0) {
                    for (std::uint8_t byte : read_bytes(file)) {
                        hash.add(static_cast<int>(byte));
                    }
                }
            }
        } else if (retroeng::file_exists(zip)) {
            hash.add(retroeng::file_size(zip));
        } else {
            return "missing";
        }
    } catch (const std::exception&) {
        return "?";
    }

    char text[16];
    std::snprintf(text, sizeof(text), "%08x", hash.value32());
    return text;
}

std::string CampaignDemo::game_name(formats::GameKind game) {
    switch (game) {
        case formats::GameKind::SkyNet:
            return "SkyNet";
        case formats::GameKind::FutureShock:
            return "FutureShock";
        case formats::GameKind::None:
            break;
    }
    return "None";
}

// ---------------------------------------------------------------- recorder

CampaignRecorder::CampaignRecorder(retroeng::DemoData demo, std::string path)
    : demo_(std::move(demo)),
      recorder_(demo_),
      path_(std::move(path)),
      difficulty_(CampaignDemo::difficulty_of(demo_)),
      robot_ai_(CampaignDemo::robot_ai_of(demo_)),
      full_pickups_(CampaignDemo::full_pickups_of(demo_)) {}

void CampaignRecorder::before_tick(enemies::DifficultyLevel difficulty,
                                   enemies::RobotAi robot_ai,
                                   campaign::FullPickups full_pickups) {
    if (difficulty != difficulty_) {
        difficulty_ = difficulty;
        recorder_.event(std::string(CampaignDemo::difficulty_event) + " " +
                        difficulty_name(difficulty));
    }
    if (robot_ai != robot_ai_) {
        robot_ai_ = robot_ai;
        recorder_.event(std::string(CampaignDemo::robot_ai_event) + " " +
                        robot_ai_name(robot_ai));
    }
    if (full_pickups != full_pickups_) {
        full_pickups_ = full_pickups;
        recorder_.event(std::string(CampaignDemo::full_pickups_event) + " " +
                        std::string(campaign::full_pickups_name(full_pickups)));
    }
}

void CampaignRecorder::after_tick(campaign::GameSession& session,
                                  const retroeng::TickInput& input) {
    std::array<std::uint32_t, SessionHash::component_count> hashes{};
    std::array<float, SessionHash::probe_count> probes{};
    SessionHash::compute(session, hashes, probes);
    recorder_.record(input,
                     std::vector<std::uint32_t>(hashes.begin(), hashes.end()),
                     std::vector<float>(probes.begin(), probes.end()));
}

void CampaignRecorder::command(
    const retroeng::commands::Command& command,
    const std::vector<std::string>& words) {
    if (CampaignDemo::recorded_commands().count(
            lower_invariant(command.name)) != 0) {
        recorder_.event(CampaignDemo::line(words));
    }
}

void CampaignRecorder::restart() {
    recorder_.event(CampaignDemo::restart_event);
}

const std::string& CampaignRecorder::save() {
    retroeng::create_directories(
        retroeng::path_parent(retroeng::full_path(path_)));
    retroeng::DemoFile::write(path_, demo_);
    return path_;
}

// ---------------------------------------------------------------- playback

CampaignPlayback::CampaignPlayback(retroeng::DemoData demo,
                                   const campaign::CampaignControls& controls,
                                   DemoChecks checks)
    : controls_(&controls),
      demo_(std::move(demo)),
      names_(controls.names()),
      cursor_(demo_, &names_),
      checks_(checks) {}

retroeng::TickInput CampaignPlayback::before_tick(
    const std::function<void(const std::string&)>& apply) {
    for (const retroeng::DemoEvent& event : cursor_.due_events()) {
        apply(event.text);
    }
    return cursor_.input();
}

const retroeng::DemoDesync* CampaignPlayback::after_tick(
    campaign::GameSession& session) {
    // A benchmark times the frames: the tick goes by unchecked.
    if (checks_ == DemoChecks::Off) {
        cursor_.skip();
        return nullptr;
    }

    std::array<std::uint32_t, SessionHash::component_count> hashes{};
    std::array<float, SessionHash::probe_count> probes{};
    SessionHash::compute(session, hashes, probes);

    // A rehash keeps the tick's checks for the new file, compares none.
    if (checks_ == DemoChecks::Rehash) {
        hashes_.insert(hashes_.end(), hashes.begin(), hashes.end());
        probes_.insert(probes_.end(), probes.begin(), probes.end());
        cursor_.skip();
        return nullptr;
    }

    return cursor_.check(hashes.data(), hashes.size(), probes.data(),
                         probes.size());
}

const retroeng::DemoDesync* CampaignPlayback::step(
    campaign::GameSession& session,
    const std::function<void(const std::string&)>& apply) {
    const retroeng::TickInput input = before_tick(apply);
    controls_->tick(session, input);
    return after_tick(session);
}

retroeng::DemoData CampaignPlayback::rehashed() const {
    // Today's components every tick, as a new recording stores them; the
    // inputs keep their recorded action ids (demo_.actions maps them).
    retroeng::DemoData demo = demo_;
    const auto& components = SessionHash::components();
    demo.hash_names.assign(components.begin(), components.end());
    const auto& probes = SessionHash::probe_names();
    demo.probe_names.assign(probes.begin(), probes.end());
    demo.hash_interval = 1;
    demo.hashes = hashes_;
    demo.probes = probes_;
    return demo;
}

std::string CampaignDemo::keep_old(const std::string& path) {
    // An earlier .old stays: the next free name takes this one
    // (ns1.sndemo.old, ns1.sndemo.old2, ...).
    std::string old = path + ".old";
    for (int n = 2; retroeng::file_exists(old); ++n) {
        old = path + ".old" + std::to_string(n);
    }
    if (!retroeng::move_file_overwrite(path, old)) {
        throw std::runtime_error("cannot rename " + path + " to " + old);
    }
    return old;
}

}  // namespace skynet::demos
