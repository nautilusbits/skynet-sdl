// Port of SkyNet.Game/Menu/MenuSettings.cs.

#if defined(_WIN32)
#define NOMINMAX
#define _CRT_SECURE_NO_WARNINGS
#endif

#include "settings/menu_settings.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <limits>
#include <system_error>
#include <utility>

#include "retroeng/core/cache_migration.h"
#include "retroeng/core/job_system.h"
#include "retroeng/core/json.h"
#include "retroeng/platform/bindings.h"
#include "retroeng/platform/input.h"
#include "retroeng/core/mod_order.h"
#include "formats/net_level_list.h"
#include "audio/sound_fonts.h"
#include "gameplay/campaign/pilot.h"
#include "net/dm_avatar_table.h"
#include "net/master_addresses.h"
#include "storage/user_folder.h"

#if defined(_WIN32)
#include <windows.h>
#elif defined(__ANDROID__)
#include <SDL3/SDL_system.h>
#include <unistd.h>
#else
#include <unistd.h>
#endif

namespace skynet::settings {

namespace {

using retroeng::JsonItem;
using retroeng::JsonKind;
using retroeng::JsonWriter;
using retroeng::platform::Bindings;
using retroeng::platform::KeyBinds;
using retroeng::platform::PadRebind;
using retroeng::platform::Rebind;
using retroeng::platform::Resolution;

struct EnumName {
    std::string_view text;
    int value;
};

std::string trim(std::string_view text) {
    std::size_t begin = 0;
    std::size_t end = text.size();
    while (begin < end &&
           (text[begin] == ' ' || text[begin] == '\t' || text[begin] == '\r' ||
            text[begin] == '\n' || text[begin] == '\v' || text[begin] == '\f')) {
        ++begin;
    }
    while (end > begin &&
           (text[end - 1] == ' ' || text[end - 1] == '\t' ||
            text[end - 1] == '\r' || text[end - 1] == '\n' ||
            text[end - 1] == '\v' || text[end - 1] == '\f')) {
        --end;
    }
    return std::string(text.substr(begin, end - begin));
}

std::string lower_ascii(std::string_view text) {
    std::string out(text);
    std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) {
        return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a')
                                    : static_cast<char>(c);
    });
    return out;
}

/// System.Enum.TryParse's name match (ignoring case) and numeric form, with
/// Enum.IsDefined's check that the number is one of the enum's.
template <typename T, std::size_t N>
T read_enum(const JsonItem& root, std::string_view name,
            const std::array<EnumName, N>& names, T fallback) {
    const JsonItem* value = root[name];
    std::string text;
    if (value == nullptr || !value->try_string(text)) {
        return fallback;
    }

    const std::string key = lower_ascii(trim(text));
    for (const EnumName& entry : names) {
        if (lower_ascii(entry.text) == key) {
            return static_cast<T>(entry.value);
        }
    }

    int number = 0;
    const std::string digits = trim(text);
    const auto parsed =
        std::from_chars(digits.data(), digits.data() + digits.size(), number);
    if (parsed.ec == std::errc() &&
        parsed.ptr == digits.data() + digits.size()) {
        for (const EnumName& entry : names) {
            if (entry.value == number) {
                return static_cast<T>(number);
            }
        }
    }
    return fallback;
}

template <typename T, std::size_t N>
std::string write_enum(T value, const std::array<EnumName, N>& names) {
    for (const EnumName& entry : names) {
        if (entry.value == static_cast<int>(value)) {
            return std::string(entry.text);
        }
    }
    return std::string(names[0].text);
}

const JsonItem* member(const JsonItem& root, std::string_view name) {
    return root[name];
}

bool is_bool(const JsonItem* value) {
    return value != nullptr &&
           (value->kind() == JsonKind::True || value->kind() == JsonKind::False);
}

bool read_bool(const JsonItem& root, std::string_view name, bool fallback) {
    const JsonItem* value = member(root, name);
    return is_bool(value) ? value->as_bool() : fallback;
}

std::string read_str(const JsonItem& root, std::string_view name) {
    const JsonItem* value = member(root, name);
    std::string text;
    return value != nullptr && value->try_string(text) ? text : std::string();
}

int read_int(const JsonItem& root, std::string_view name, int fallback,
             int min, int max) {
    const JsonItem* value = member(root, name);
    int number = 0;
    return value != nullptr && value->try_int(number) && number >= min &&
                   number <= max
               ? number
               : fallback;
}

constexpr std::array<EnumName, 3> k_detail = {
    EnumName{"Low", 0}, EnumName{"Medium", 1}, EnumName{"High", 2}};
constexpr std::array<EnumName, 2> k_hud_art = {
    EnumName{"LowRes", 0}, EnumName{"HiRes", 1}};
constexpr std::array<EnumName, 2> k_hud_style = {
    EnumName{"Classic", 0}, EnumName{"Modern", 1}};
constexpr std::array<EnumName, 4> k_crosshair = {
    EnumName{"Current", 0}, EnumName{"Dos", 1}, EnumName{"Dot", 2},
    EnumName{"Cross", 3}};
constexpr std::array<EnumName, 4> k_ui_scale = {
    EnumName{"Auto", 0}, EnumName{"X1", 1}, EnumName{"X1_5", 2},
    EnumName{"X2", 3}};
constexpr std::array<EnumName, 3> k_difficulty = {
    EnumName{"Low", 0}, EnumName{"Medium", 1}, EnumName{"High", 2}};
constexpr std::array<EnumName, 2> k_robot_ai = {
    EnumName{"Classic", 0}, EnumName{"Improved", 1}};
constexpr std::array<EnumName, 2> k_full_pickups = {
    EnumName{"Take", 0}, EnumName{"Leave", 1}};
constexpr std::array<EnumName, 2> k_music_synth = {
    EnumName{"Original", 0}, EnumName{"SoundFont", 1}};
constexpr std::array<EnumName, 3> k_window_mode = {
    EnumName{"Windowed", 0}, EnumName{"Borderless", 1},
    EnumName{"Fullscreen", 2}};
constexpr std::array<EnumName, 3> k_vsync = {
    EnumName{"On", 0}, EnumName{"Off", 1}, EnumName{"Adaptive", 2}};
constexpr std::array<EnumName, 2> k_look = {
    EnumName{"Original", 0}, EnumName{"Enhanced", 1}};
constexpr std::array<EnumName, 3> k_render_style = {
    EnumName{"Default", 0}, EnumName{"Ascii", 1}, EnumName{"Engraving", 2}};
constexpr std::array<EnumName, 3> k_ascii_colour = {
    EnumName{"Source", 0}, EnumName{"Green", 1}, EnumName{"Amber", 2}};
constexpr std::array<EnumName, 3> k_shadows = {
    EnumName{"Off", 0}, EnumName{"Low", 1}, EnumName{"High", 2}};
constexpr std::array<EnumName, 4> k_anti_aliasing = {
    EnumName{"Off", 0}, EnumName{"Fxaa", 1}, EnumName{"Msaa2", 2},
    EnumName{"Msaa4", 3}};
constexpr std::array<EnumName, 4> k_relief = {
    EnumName{"Off", 0}, EnumName{"Low", 1}, EnumName{"Medium", 2},
    EnumName{"High", 3}};
constexpr std::array<EnumName, 3> k_particles = {
    EnumName{"Off", 0}, EnumName{"Low", 1}, EnumName{"High", 2}};
constexpr std::array<EnumName, 7> k_texture_filtering = {
    EnumName{"Nearest", 0},       EnumName{"Bilinear", 1},
    EnumName{"Trilinear", 2},     EnumName{"Anisotropic2", 3},
    EnumName{"Anisotropic4", 4},  EnumName{"Anisotropic8", 5},
    EnumName{"Anisotropic16", 6}};
constexpr std::array<EnumName, 3> k_head_tracking = {
    EnumName{"Off", 0}, EnumName{"Gyro", 1}, EnumName{"Scripted", 2}};
constexpr std::array<EnumName, 2> k_aim = {
    EnumName{"Coupled", 0}, EnumName{"Decoupled", 1}};
constexpr std::array<EnumName, 5> k_screen_brightness = {
    EnumName{"Auto", 0}, EnumName{"System", 1}, EnumName{"Percent50", 2},
    EnumName{"Percent75", 3}, EnumName{"Max", 4}};
constexpr std::array<EnumName, 2> k_pad_sticks = {
    EnumName{"LeftMoves", 0}, EnumName{"RightMoves", 1}};

bool known_scale(int scale) {
    if (scale == retroeng::render::Renderer::auto_scale) {
        return true;
    }
    for (int i = 0; i < retroeng::render::Renderer::scale_count; ++i) {
        if (retroeng::render::Renderer::scales[i] == scale) {
            return true;
        }
    }
    return false;
}

bool known_viewer(std::string_view name) {
    if (lower_ascii(trim(name)) == "custom") {
        return true;
    }
    return retroeng::render::LensProfile::preset(name).has_value();
}

void write_bindings(
    JsonWriter& writer, std::string_view key,
    const std::map<std::string, std::vector<std::string>>& bindings) {
    writer.write_property_name(key);
    writer.write_start_object();
    for (const auto& [name, controls] : bindings) {
        writer.write_property_name(name);
        writer.write_start_array();
        for (const std::string& control : controls) {
            writer.write_string_value(control);
        }
        writer.write_end_array();
    }
    writer.write_end_object();
}

/// An object of action name -> control names into `into` (absent: nothing).
void read_bindings(
    const JsonItem* value,
    std::map<std::string, std::vector<std::string>>& into) {
    if (value == nullptr || value->kind() != JsonKind::Object) {
        return;
    }
    for (const auto& [name, item] : value->members()) {
        if (item->kind() != JsonKind::Array) {
            continue;
        }
        std::vector<std::string> controls;
        for (const auto& control : item->items()) {
            std::string text;
            if (control->try_string(text)) {
                controls.push_back(std::move(text));
            }
        }
        into[name] = std::move(controls);
    }
}

void write_command_binds(JsonWriter& writer, const KeyBinds::Lines& binds) {
    writer.write_property_name("commandBinds");
    writer.write_start_object();
    for (const auto& [key, line] : binds) {
        writer.write_string(key, line);
    }
    writer.write_end_object();
}

/// An object of key name -> console line into `into` (absent: nothing).
void read_command_binds(const JsonItem* value, KeyBinds::Lines& into) {
    if (value == nullptr || value->kind() != JsonKind::Object) {
        return;
    }
    for (const auto& [key, item] : value->members()) {
        std::string line;
        if (item->try_string(line) && !trim(line).empty()) {
            into[key] = trim(line);
        }
    }
}

// TOUCH LAYOUT's places: label -> text, ordinal keys (TouchLayout checks the
// text).
void write_touch_layout(JsonWriter& writer,
                        const std::map<std::string, std::string>& places) {
    writer.write_property_name("touchLayout");
    writer.write_start_object();
    for (const auto& [label, place] : places) {
        writer.write_string(label, place);
    }
    writer.write_end_object();
}

void read_touch_layout(const JsonItem* value,
                       std::map<std::string, std::string>& into) {
    if (value == nullptr || value->kind() != JsonKind::Object) {
        return;
    }
    for (const auto& [label, item] : value->members()) {
        std::string place;
        if (item->try_string(place) && !trim(place).empty()) {
            into[label] = trim(place);
        }
    }
}

NetMenuSettings load_net(const JsonItem& e) {
    NetMenuSettings n;
    n.name = net::DmProtocol::clean_text(
        read_str(e, "name"), net::DmProtocol::max_name_length);
    n.terminator = read_bool(e, "terminator", false);
    n.avatar = read_int(e, "avatar", 0, 0, net::DmAvatarTable::count);
    n.arena = read_int(e, "arena", 0, 0, 999);
    n.max_players = read_int(e, "maxPlayers", NetMenuSettings::default_max_players,
                             0, net::DmProtocol::max_peers);
    n.time_limit = read_int(e, "timeLimit", NetMenuSettings::default_time, 0,
                            NetMenuSettings::max_time);
    n.frag_limit = read_int(e, "fragLimit", NetMenuSettings::default_frags, 0,
                            NetMenuSettings::max_frags);
    const int goal = read_int(e, "goal", -1, -1, 3);
    if (goal >= 0) {
        n.goal = static_cast<net::DmGoal>(goal);
    }
    n.cheats = read_bool(e, "cheats", false);
    n.classes = net::DmClassRules::Balanced;
    if (const JsonItem* classes = member(e, "classes");
        classes != nullptr && classes->kind() == JsonKind::String) {
        if (const auto rules = net::DmProtocol::parse_rules(
                classes->as_string())) {
            n.classes = *rules;
        }
    }
    n.bots = read_int(e, "bots", NetMenuSettings::default_bots, 0,
                      NetMenuSettings::max_bots);
    n.bot_skill = read_int(e, "botSkill", NetMenuSettings::default_bot_skill,
                           0, 2);
    n.port = read_int(e, "port", NetMenuSettings::default_port, 1024, 65535);
    n.address =
        net::DmProtocol::clean_text(read_str(e, "address"), 64);
    if (const JsonItem* master = member(e, "master");
        master != nullptr && master->kind() == JsonKind::String) {
        n.master = net::DmProtocol::clean_text(master->as_string(), 128);
    }
    n.public_game = read_bool(e, "public", false);
    n.dedicated = read_bool(e, "dedicated", false);

    if (is_bool(member(e, "replenish"))) {
        n.replenish = member(e, "replenish")->as_bool();
    }

    if (const JsonItem* items = member(e, "items");
        items != nullptr && items->kind() == JsonKind::Object) {
        std::map<std::string, int> map;
        for (const char* key : formats::NetLevelList::item_keys()) {
            const int value =
                read_int(*items, key, -1, 0, NetMenuSettings::max_items);
            if (value >= 0) {
                map[key] = value;
            }
        }
        n.items = std::move(map);
    }
    return n;
}

void write_net(JsonWriter& w, const NetMenuSettings& n) {
    w.write_property_name("net");
    w.write_start_object();
    w.write_string("name", n.name);
    w.write_boolean("terminator", n.terminator);
    w.write_number("avatar", n.avatar);
    w.write_number("arena", n.arena);
    w.write_number("maxPlayers", n.max_players);
    w.write_number("timeLimit", n.time_limit);
    w.write_number("fragLimit", n.frag_limit);
    if (n.goal.has_value()) {
        w.write_number("goal", static_cast<int>(*n.goal));
    }
    w.write_boolean("cheats", n.cheats);
    w.write_string("classes", n.classes == net::DmClassRules::Dos ? "dos"
                                                                  : "balanced");
    w.write_number("bots", n.bots);
    w.write_number("botSkill", n.bot_skill);
    w.write_number("port", n.port);
    if (n.replenish.has_value()) {
        w.write_boolean("replenish", *n.replenish);
    }
    if (n.items.has_value()) {
        w.write_property_name("items");
        w.write_start_object();
        for (const char* key : formats::NetLevelList::item_keys()) {
            const auto found = n.items->find(key);
            if (found != n.items->end()) {
                w.write_number(key, found->second);
            }
        }
        w.write_end_object();
    }
    w.write_string("address", n.address);
    w.write_string("master", n.master);
    w.write_boolean("public", n.public_game);
    w.write_boolean("dedicated", n.dedicated);
    w.write_end_object();
}

std::optional<std::string> read_bytes(const std::string& path) {
    std::ifstream in(std::filesystem::u8path(path), std::ios::binary);
    if (!in) {
        return std::nullopt;
    }
    std::string text((std::istreambuf_iterator<char>(in)),
                     std::istreambuf_iterator<char>());
    if (in.bad()) {
        return std::nullopt;
    }
    return text;
}

int copy_if_absent(const std::filesystem::path& from,
                   const std::filesystem::path& to) {
    std::error_code error;
    if (!std::filesystem::exists(from, error) ||
        std::filesystem::exists(to, error)) {
        return 0;
    }
    if (!to.parent_path().empty()) {
        std::filesystem::create_directories(to.parent_path(), error);
    }
    std::filesystem::copy_file(from, to,
                               std::filesystem::copy_options::none, error);
    return error ? 0 : 1;
}

bool same_folder(const std::filesystem::path& a,
                 const std::filesystem::path& b) {
    std::error_code error;
    const std::filesystem::path left = std::filesystem::weakly_canonical(a, error);
    const std::filesystem::path right =
        std::filesystem::weakly_canonical(b, error);
    if (error) {
        return a == b;
    }
#if defined(_WIN32)
    std::string l = left.u8string();
    std::string r = right.u8string();
    std::transform(l.begin(), l.end(), l.begin(), [](unsigned char c) {
        return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a')
                                    : static_cast<char>(c);
    });
    std::transform(r.begin(), r.end(), r.begin(), [](unsigned char c) {
        return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a')
                                    : static_cast<char>(c);
    });
    while (!l.empty() && (l.back() == '/' || l.back() == '\\')) {
        l.pop_back();
    }
    while (!r.empty() && (r.back() == '/' || r.back() == '\\')) {
        r.pop_back();
    }
    return l == r;
#else
    return left == right;
#endif
}

}  // namespace

bool NetMenuSettings::master_set(std::string_view address) {
    return net::MasterAddresses::usable(address);
}

std::optional<Resolution> MenuSettings::fullscreen_size() const {
    if (fullscreen_width > 0 && fullscreen_height > 0) {
        return Resolution{fullscreen_width, fullscreen_height};
    }
    return std::nullopt;
}

void MenuSettings::set_fullscreen_size(std::optional<Resolution> size) {
    fullscreen_width = size.has_value() ? size->width : 0;
    fullscreen_height = size.has_value() ? size->height : 0;
}

Resolution MenuSettings::window_size() const {
    return Resolution{window_width, window_height};
}

void MenuSettings::set_window_size(const Resolution& size) {
    window_width = size.width;
    window_height = size.height;
}

float MenuSettings::gamma() const {
    return static_cast<float>(std::clamp(brightness, MenuSettings::min_brightness,
                                         MenuSettings::max_brightness)) /
           100.0f;
}

float MenuSettings::ambient_scale() const {
    return static_cast<float>(
               std::clamp(ambient, MenuSettings::min_ambient, MenuSettings::max_ambient)) /
           100.0f;
}

int MenuSettings::mouse_lit(int value) {
    if (value <= MenuSettings::mouse_steps) {
        return std::clamp(MenuSettings::mouse_steps + 1 - value, 1, MenuSettings::mouse_steps);
    }

    // A divisor of the file between two steps shows as the slower one.
    const auto step = std::lower_bound(mouse_slow.begin(), mouse_slow.end() - 1, value);
    return -static_cast<int>(step - mouse_slow.begin());
}

int MenuSettings::mouse_value(int lit) {
    if (lit >= 1) {
        return MenuSettings::mouse_steps + 1 - std::min(lit, MenuSettings::mouse_steps);
    }

    return mouse_slow[static_cast<std::size_t>(-std::max(lit, mouse_min_lit))];
}

float MenuSettings::mouse_scale_x() const {
    return static_cast<float>(mouse_default) /
           static_cast<float>(std::clamp(mouse_h, 1, MenuSettings::mouse_slowest));
}

float MenuSettings::mouse_scale_y() const {
    return static_cast<float>(mouse_default) /
           static_cast<float>(std::clamp(mouse_v, 1, MenuSettings::mouse_slowest));
}

void MenuSettings::apply_look(retroeng::platform::Input& input) const {
    input.set_mouse_scale_x(mouse_scale_x());
    input.set_mouse_scale_y(mouse_scale_y());
    input.set_invert_mouse(mouse_invert_y);
    input.set_pad_scale_x(
        static_cast<float>(std::clamp(pad_h, MenuSettings::min_pad_look, MenuSettings::max_pad_look)) /
        100.0f);
    input.set_pad_scale_y(
        static_cast<float>(std::clamp(pad_v, MenuSettings::min_pad_look, MenuSettings::max_pad_look)) /
        100.0f);
    input.set_invert_pad(pad_invert_y);
    input.set_pad_dead_zone(
        static_cast<float>(std::clamp(pad_dead_zone, MenuSettings::min_pad_dead_zone,
                                      MenuSettings::max_pad_dead_zone)) /
        100.0f);
    input.set_pad_sticks(pad_sticks);
}

float MenuSettings::sound_gain() const {
    return static_cast<float>(std::clamp(sound_volume, 0, MenuSettings::volume_steps)) /
           static_cast<float>(MenuSettings::volume_steps);
}

float MenuSettings::music_gain() const {
    return static_cast<float>(std::clamp(music_volume, 0, MenuSettings::volume_steps)) /
           static_cast<float>(MenuSettings::volume_steps);
}

LensProfile MenuSettings::lens() const {
    LensProfile lens = LensProfile::preset(viewer).value_or(
        LensProfile{static_cast<float>(lens_k1) / 100.0f,
                    static_cast<float>(lens_k2) / 100.0f});
    lens.canvas_scale = static_cast<float>(hud_size) / 100.0f;
    lens.canvas_lift = static_cast<float>(hud_lift) / 100.0f;
    return lens;
}

// ---- settings file ----

std::string SettingsStore::default_path() {
    return (std::filesystem::u8path(storage::user_folder()) / file_name)
        .u8string();
}

std::string SettingsStore::log_folder() {
    return (std::filesystem::u8path(storage::app_data_folder()) / "logs")
        .u8string();
}

int SettingsStore::copy_from_app_data() {
    return copy_from_app_data(storage::app_data_folder(), storage::user_folder());
}

int SettingsStore::copy_from_app_data(const std::string& from_folder,
                                      const std::string& to_folder) {
    // The console's history in the cache.
    constexpr const char* history = "console-history.txt";
    const std::filesystem::path from = std::filesystem::u8path(from_folder);
    const std::filesystem::path to = std::filesystem::u8path(to_folder);
    std::error_code error;
    if (same_folder(from, to) || !std::filesystem::exists(from, error)) {
        return 0;
    }

    int copied = copy_if_absent(from / file_name, to / file_name);
    // The history straight into the cache, where the console keeps it.
    copied += copy_if_absent(from / history,
                             to / retroeng::CacheRoot::name / history);

    const std::filesystem::path saves = from / "saves";
    if (std::filesystem::exists(saves, error)) {
        for (std::filesystem::recursive_directory_iterator it(saves, error), end;
             !error && it != end; it.increment(error)) {
            if (!it->is_regular_file(error) ||
                it->path().extension() != ".sav") {
                continue;
            }
            const std::filesystem::path relative =
                std::filesystem::relative(it->path(), saves, error);
            if (error) {
                continue;
            }
            copied += copy_if_absent(it->path(), to / "saves" / relative);
        }
    }
    return copied;
}

bool SettingsStore::is_own_or_absent(const std::string& path) {
    std::error_code error;
    if (!std::filesystem::exists(std::filesystem::u8path(path), error)) {
        return true;
    }
    const std::optional<std::string> bytes = read_bytes(path);
    if (!bytes.has_value()) {
        return false;
    }
    try {
        const JsonItem root = JsonItem::parse(*bytes);
        const JsonItem* format_item = root["format"];
        std::string text;
        return format_item != nullptr && format_item->try_string(text) &&
               text == format;
    } catch (const retroeng::JsonDataException&) {
        return false;
    }
}

bool SettingsStore::has_detail(const std::string& path) {
    std::error_code error;
    if (!std::filesystem::exists(std::filesystem::u8path(path), error) || !is_own_or_absent(path)) {
        return false;
    }

    const std::optional<std::string> bytes = read_bytes(path);
    if (!bytes.has_value()) {
        return false;
    }

    try {
        const JsonItem root = JsonItem::parse(*bytes);
        return root["detail"] != nullptr;
    } catch (const retroeng::JsonDataException&) {
        return false;
    }
}

MenuSettings SettingsStore::load(const std::string& path) {
    MenuSettings s;
    std::error_code error;
    if (!std::filesystem::exists(std::filesystem::u8path(path), error) || !is_own_or_absent(path)) {
        return s;
    }

    const std::optional<std::string> bytes = read_bytes(path);
    if (!bytes.has_value()) {
        return s;
    }

    try {
        const JsonItem root = JsonItem::parse(*bytes);
        s.detail = read_enum<Detail>(root, "detail", k_detail, s.detail);
        // Files before version 2 saved the DOS art as the default: they get
        // the 640 x 480 set once (C# MenuSettings.HiResHudVersion).
        const int file_version = read_int(root, "version", 1, 1, std::numeric_limits<int>::max());
        if (file_version >= 2) {
            s.hud_art = read_enum(root, "hudArt", k_hud_art, s.hud_art);
        }
        s.hud_style =
            read_enum(root, "hudStyle", k_hud_style, s.hud_style);
        s.crosshair =
            read_enum(root, "crosshair", k_crosshair, s.crosshair);
        s.ui_scale =
            read_enum(root, "uiScale", k_ui_scale, s.ui_scale);
        s.difficulty =
            read_enum(root, "difficulty", k_difficulty, s.difficulty);
        s.robot_ai =
            read_enum(root, "robotAi", k_robot_ai, s.robot_ai);
        s.full_pickups = read_enum(root, "fullPickups", k_full_pickups,
                                   s.full_pickups);
        s.music_synth =
            read_enum(root, "musicSynth", k_music_synth, s.music_synth);
        s.sound_font =
            audio::SoundFonts::from_setting(read_str(root, "soundFont"));
        s.data_root = read_str(root, "dataRoot");
        s.sound_volume =
            read_int(root, "soundVolume", s.sound_volume, 0, MenuSettings::volume_steps);
        s.music_volume =
            read_int(root, "musicVolume", s.music_volume, 0, MenuSettings::volume_steps);
        s.window_mode =
            read_enum(root, "windowMode", k_window_mode, s.window_mode);
        const int w = read_int(root, "windowWidth", -1, MenuSettings::min_window_side,
                               MenuSettings::max_window_side);
        const int h = read_int(root, "windowHeight", -1, MenuSettings::min_window_side,
                               MenuSettings::max_window_side);
        if (w > 0 && h > 0) {
            s.window_width = w;
            s.window_height = h;
        }
        const int fw = read_int(root, "fullscreenWidth", -1, MenuSettings::min_window_side,
                                MenuSettings::max_window_side);
        const int fh = read_int(root, "fullscreenHeight", -1, MenuSettings::min_window_side,
                                MenuSettings::max_window_side);
        if (fw > 0 && fh > 0) {
            s.fullscreen_width = fw;
            s.fullscreen_height = fh;
        }

        s.vsync = read_enum(root, "vsync", k_vsync, s.vsync);
        const int scale = read_int(root, "renderScale", s.render_scale,
                                   retroeng::render::Renderer::auto_scale,
                                   std::numeric_limits<int>::max());
        if (known_scale(scale)) {
            s.render_scale = scale;
        }
        s.brightness =
            read_int(root, "brightness", s.brightness, MenuSettings::min_brightness,
                     MenuSettings::max_brightness);
        s.look = read_enum(root, "look", k_look, s.look);
        s.style = read_enum(root, "renderer", k_render_style, s.style);
        s.ascii_colour =
            read_enum(root, "asciiColour", k_ascii_colour, s.ascii_colour);
        s.shadows = read_enum(root, "shadows", k_shadows, s.shadows);
        s.anti_aliasing = read_enum(root, "antiAliasing", k_anti_aliasing,
                                    s.anti_aliasing);
        const int budget =
            read_int(root, "lightBudget", s.light_budget, 1,
                     std::numeric_limits<int>::max());
        if (budget == MenuSettings::low_light_budget || budget == MenuSettings::high_light_budget) {
            s.light_budget = budget;
        }
        s.ambient =
            read_int(root, "ambient", s.ambient, MenuSettings::min_ambient, MenuSettings::max_ambient);
        s.ambient_occlusion =
            read_bool(root, "ambientOcclusion", s.ambient_occlusion);
        s.glow = read_bool(root, "glow", s.glow);
        s.black_sky = read_bool(root, "blackSky", s.black_sky);
        // Before the levels: an on / off "surfaceRelief" (on: MEDIUM, the
        // strength it had then).
        if (member(root, "relief") != nullptr) {
            s.relief = read_enum(root, "relief", k_relief, s.relief);
        } else if (is_bool(member(root, "surfaceRelief"))) {
            s.relief = member(root, "surfaceRelief")->as_bool()
                           ? ReliefLevel::Medium
                           : ReliefLevel::Off;
        }
        s.particles =
            read_enum(root, "particles", k_particles, s.particles);
        s.texture_filtering =
            read_enum(root, "textureFiltering", k_texture_filtering,
                      s.texture_filtering);
        s.player_name = campaign::Pilot::capitalise(campaign::Pilot::clean(
            read_str(root, "playerName"), campaign::Pilot::name_length));
        s.call_sign = campaign::Pilot::capitalise(campaign::Pilot::clean(
            read_str(root, "callSign"), campaign::Pilot::call_sign_length));
        s.reverse_stereo = read_bool(root, "reverseStereo", s.reverse_stereo);
        s.show_fps = read_bool(root, "showFps", s.show_fps);
        s.workers = read_int(root, "workers", s.workers, MenuSettings::auto_workers,
                             retroeng::JobSystem::max_workers);
        s.debug_overlay = read_bool(root, "debugOverlay", s.debug_overlay);
        if (const auto stereo =
                retroeng::render::StereoOutput::parse(read_str(root, "stereo"));
            stereo.has_value()) {
            s.stereo = stereo->name();
        }
        s.stereo_separation =
            read_int(root, "stereoSeparation", s.stereo_separation, 0,
                     MenuSettings::max_stereo_separation);
        s.stereo_depth = read_int(root, "stereoDepth", s.stereo_depth,
                                  MenuSettings::min_stereo_depth, MenuSettings::max_stereo_depth);
        s.canvas_depth =
            read_int(root, "canvasDepth", s.canvas_depth, 0, MenuSettings::max_canvas_depth);
        const std::string viewer = read_str(root, "viewer");
        if (known_viewer(viewer)) {
            s.viewer = viewer;
        }
        s.lens_k1 = read_int(root, "lensK1", s.lens_k1, 0, MenuSettings::max_lens_k);
        s.lens_k2 = read_int(root, "lensK2", s.lens_k2, 0, MenuSettings::max_lens_k);
        s.hud_size = read_int(root, "hudSize", s.hud_size, MenuSettings::min_hud_size,
                              MenuSettings::max_hud_size);
        s.hud_lift = read_int(root, "hudLift", s.hud_lift, 0, MenuSettings::max_hud_lift);
        s.head_tracking =
            read_enum(root, "headTracking", k_head_tracking, s.head_tracking);
        s.aim = read_enum(root, "aim", k_aim, s.aim);
        s.screen_brightness = read_enum(root, "screenBrightness",
                                        k_screen_brightness,
                                        s.screen_brightness);
        s.mouse_h = read_int(root, "mouseH", s.mouse_h, 1, MenuSettings::mouse_slowest);
        s.mouse_v = read_int(root, "mouseV", s.mouse_v, 1, MenuSettings::mouse_slowest);
        s.mouse_invert_y = read_bool(root, "mouseInvertY", s.mouse_invert_y);
        s.pad_h = read_int(root, "padH", s.pad_h, MenuSettings::min_pad_look, MenuSettings::max_pad_look);
        s.pad_v = read_int(root, "padV", s.pad_v, MenuSettings::min_pad_look, MenuSettings::max_pad_look);
        s.pad_invert_y = read_bool(root, "padInvertY", s.pad_invert_y);
        s.pad_dead_zone = read_int(root, "padDeadZone", s.pad_dead_zone,
                                   MenuSettings::min_pad_dead_zone, MenuSettings::max_pad_dead_zone);
        s.pad_vibration = read_bool(root, "padVibration", s.pad_vibration);
        s.pad_sticks =
            read_enum(root, "padSticks", k_pad_sticks, s.pad_sticks);

        s.hires_notice_seen =
            read_bool(root, "hiresNoticeSeen", s.hires_notice_seen);
        s.ignored_data = read_str(root, "ignoredData");
        if (const JsonItem* mods = member(root, "mods");
            mods != nullptr && mods->kind() == JsonKind::Array) {
            std::vector<std::string> names;
            for (const auto& item : mods->items()) {
                std::string text;
                if (item->try_string(text)) {
                    names.push_back(std::move(text));
                }
            }
            s.mods = retroeng::ModOrder::clean(std::move(names));
        }

        if (const JsonItem* n = member(root, "net");
            n != nullptr && n->kind() == JsonKind::Object) {
            s.net = load_net(*n);
        }

        read_bindings(member(root, "bindings"), s.bindings);
        read_bindings(member(root, "padBindings"), s.pad_bindings);
        read_command_binds(member(root, "commandBinds"), s.command_binds);
        read_touch_layout(member(root, "touchLayout"), s.touch_layout);
    } catch (const retroeng::JsonDataException&) {
        return MenuSettings{};
    }

    return s;
}

SaveResult SettingsStore::save(const MenuSettings& settings,
                               const std::string& path) {
    if (!is_own_or_absent(path)) {
        return SaveResult::ForeignFile;
    }

    std::error_code error;
    const std::filesystem::path target =
        std::filesystem::u8path(path).lexically_normal();
    if (!target.parent_path().empty()) {
        std::filesystem::create_directories(target.parent_path(), error);
    }

    std::filesystem::path temp = target;
    temp += ".tmp";
    {
        std::ofstream out(temp, std::ios::binary | std::ios::trunc);
        if (!out) {
            return SaveResult::Failed;
        }
        const std::string text = serialize(settings);
        out.write(text.data(), static_cast<std::streamsize>(text.size()));
        out.flush();
        if (!out) {
            out.close();
            std::filesystem::remove(temp, error);
            return SaveResult::Failed;
        }
    }

    std::filesystem::rename(temp, target, error);
    if (error) {
        // Windows keeps an existing target only sometimes; retry the way
        // File.Move(overwrite: true) ends up.
        std::filesystem::remove(target, error);
        error.clear();
        std::filesystem::rename(temp, target, error);
    }
    if (error) {
        std::filesystem::remove(temp, error);
        return SaveResult::Failed;
    }
    return SaveResult::Saved;
}

bool SettingsStore::create_if_missing(const std::string& path,
                                      const Bindings& bindings) {
    std::error_code error;
    if (std::filesystem::exists(std::filesystem::u8path(path), error)) {
        return false;
    }

    MenuSettings s;
    s.bindings = Rebind::snapshot(bindings);
    s.pad_bindings = PadRebind::snapshot(bindings);
    return save(s, path) == SaveResult::Saved;
}

std::string SettingsStore::serialize(const MenuSettings& s) {
    JsonWriter w(true, "\n");
    w.write_start_object();
    w.write_string("format", format);
    w.write_number("version", version);
    w.write_string("detail", write_enum(s.detail, k_detail));
    w.write_number("soundVolume", s.sound_volume);
    w.write_number("musicVolume", s.music_volume);
    w.write_boolean("reverseStereo", s.reverse_stereo);
    w.write_string("hudArt", write_enum(s.hud_art, k_hud_art));
    w.write_string("hudStyle", write_enum(s.hud_style, k_hud_style));
    w.write_string("crosshair", write_enum(s.crosshair, k_crosshair));
    w.write_string("uiScale", write_enum(s.ui_scale, k_ui_scale));
    w.write_string("difficulty", write_enum(s.difficulty, k_difficulty));
    w.write_string("robotAi", write_enum(s.robot_ai, k_robot_ai));
    w.write_string("fullPickups",
                   write_enum(s.full_pickups, k_full_pickups));
    w.write_string("musicSynth", write_enum(s.music_synth, k_music_synth));
    w.write_string("soundFont", s.sound_font);
    if (!s.data_root.empty()) {
        w.write_string("dataRoot", s.data_root);
    }
    w.write_number("windowWidth", s.window_width);
    w.write_number("windowHeight", s.window_height);
    w.write_string("windowMode", write_enum(s.window_mode, k_window_mode));
    w.write_number("fullscreenWidth", s.fullscreen_width);
    w.write_number("fullscreenHeight", s.fullscreen_height);
    w.write_string("vsync", write_enum(s.vsync, k_vsync));
    w.write_number("renderScale", s.render_scale);
    w.write_number("brightness", s.brightness);
    w.write_string("look", write_enum(s.look, k_look));
    w.write_string("renderer", write_enum(s.style, k_render_style));
    w.write_string("asciiColour",
                   write_enum(s.ascii_colour, k_ascii_colour));
    w.write_string("shadows", write_enum(s.shadows, k_shadows));
    w.write_string("antiAliasing",
                   write_enum(s.anti_aliasing, k_anti_aliasing));
    w.write_number("lightBudget", s.light_budget);
    w.write_number("ambient", s.ambient);
    w.write_boolean("ambientOcclusion", s.ambient_occlusion);
    w.write_boolean("glow", s.glow);
    w.write_boolean("blackSky", s.black_sky);
    w.write_string("relief", write_enum(s.relief, k_relief));
    w.write_string("particles", write_enum(s.particles, k_particles));
    w.write_string("textureFiltering",
                   write_enum(s.texture_filtering, k_texture_filtering));
    w.write_string("playerName", s.player_name);
    w.write_string("callSign", s.call_sign);
    w.write_boolean("showFps", s.show_fps);
    w.write_number("workers", s.workers);
    w.write_boolean("debugOverlay", s.debug_overlay);
    w.write_string("stereo", s.stereo);
    w.write_number("stereoSeparation", s.stereo_separation);
    w.write_number("stereoDepth", s.stereo_depth);
    w.write_number("canvasDepth", s.canvas_depth);
    w.write_string("viewer", s.viewer);
    w.write_number("lensK1", s.lens_k1);
    w.write_number("lensK2", s.lens_k2);
    w.write_number("hudSize", s.hud_size);
    w.write_number("hudLift", s.hud_lift);
    w.write_string("headTracking",
                   lower_ascii(write_enum(s.head_tracking, k_head_tracking)));
    w.write_string("aim", lower_ascii(write_enum(s.aim, k_aim)));
    w.write_string(
        "screenBrightness",
        lower_ascii(write_enum(s.screen_brightness, k_screen_brightness)));
    w.write_number("mouseH", s.mouse_h);
    w.write_number("mouseV", s.mouse_v);
    w.write_boolean("mouseInvertY", s.mouse_invert_y);
    w.write_number("padH", s.pad_h);
    w.write_number("padV", s.pad_v);
    w.write_boolean("padInvertY", s.pad_invert_y);
    w.write_number("padDeadZone", s.pad_dead_zone);
    w.write_boolean("padVibration", s.pad_vibration);
    w.write_string("padSticks",
                   lower_ascii(write_enum(s.pad_sticks, k_pad_sticks)));
    w.write_boolean("hiresNoticeSeen", s.hires_notice_seen);
    w.write_string("ignoredData", s.ignored_data);
    w.write_property_name("mods");
    w.write_start_array();
    for (const std::string& mod : s.mods) {
        w.write_string_value(mod);
    }
    w.write_end_array();
    write_net(w, s.net);
    write_bindings(w, "bindings", s.bindings);
    write_bindings(w, "padBindings", s.pad_bindings);
    write_command_binds(w, s.command_binds);
    write_touch_layout(w, s.touch_layout);
    w.write_end_object();
    return w.take_text();
}

std::string SettingsStore::text(const MenuSettings& settings) {
    return serialize(settings);
}

}  // namespace skynet::settings
