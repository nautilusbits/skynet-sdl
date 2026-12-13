#include "editor/editor_prefs.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <filesystem>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
// windef.h spells these empty; the engine's headers use them as names
// (Level::far(), Lens' near and far).
#undef near
#undef far
#endif

#include "retroeng/core/cache_migration.h"
#include "retroeng/core/file_io.h"
#include "retroeng/core/json.h"
#include "retroeng/core/log.h"
#include "retroeng/editor/transform_gizmo.h"
#include "retroeng/core/mod_order.h"
#include "settings/menu_settings.h"
#include "storage/user_folder.h"

namespace skynet::editor {
namespace {

using retroeng::JsonDataException;
using retroeng::JsonItem;
using retroeng::JsonKind;
using retroeng::JsonMember;
using retroeng::JsonPtr;
using retroeng::JsonWriter;

// ---- text and numbers -------------------------------------------------------

std::string trim(std::string_view text) {
    std::size_t begin = 0;
    std::size_t end = text.size();
    while (begin < end &&
           std::isspace(static_cast<unsigned char>(text[begin])) != 0) {
        ++begin;
    }
    while (end > begin &&
           std::isspace(static_cast<unsigned char>(text[end - 1])) != 0) {
        --end;
    }
    return std::string(text.substr(begin, end - begin));
}

std::string lower_ascii(std::string_view text) {
    std::string result(text);
    for (char& c : result) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return result;
}

/// A whole number as C# Enum.TryParse takes one; false for anything else.
bool parse_integer(std::string_view text, long long& value) {
    const std::string trimmed = trim(text);
    if (trimmed.empty()) {
        return false;
    }
    std::size_t start = 0;
    bool negative = false;
    if (trimmed[0] == '+' || trimmed[0] == '-') {
        negative = trimmed[0] == '-';
        start = 1;
    }
    if (start == trimmed.size()) {
        return false;
    }
    const char* first = trimmed.data() + start;
    const char* last = trimmed.data() + trimmed.size();
    long long parsed = 0;
    const std::from_chars_result result = std::from_chars(first, last, parsed);
    if (result.ec != std::errc() || result.ptr != last) {
        return false;
    }
    value = negative ? -parsed : parsed;
    return true;
}

/// C# float.IsFinite plus a read as a float; nullopt for a non-finites or a
/// number outside float's range.
std::optional<float> number_member(const JsonItem& object, std::string_view name) {
    const JsonItem* item = object[name];
    if (item == nullptr || item->kind() != JsonKind::Number) {
        return std::nullopt;
    }
    double parsed = 0.0;
    try {
        parsed = item->as_double();
    } catch (const JsonDataException&) {
        return std::nullopt;
    }
    if (!std::isfinite(parsed) ||
        std::fabs(parsed) > static_cast<double>(std::numeric_limits<float>::max())) {
        return std::nullopt;
    }
    const float value = static_cast<float>(parsed);
    return std::isfinite(value) ? std::optional<float>(value) : std::nullopt;
}

/// `name` as a finite float in min..max; `fallback` when it is missing or not a
/// number.
float read_float(const JsonItem& root, std::string_view name, float fallback,
                 float min, float max) {
    const std::optional<float> value = number_member(root, name);
    return value.has_value() ? std::clamp(*value, min, max) : fallback;
}

bool read_bool(const JsonItem& root, std::string_view name, bool fallback) {
    const JsonItem* value = root[name];
    return value != nullptr &&
                   (value->kind() == JsonKind::True || value->kind() == JsonKind::False)
               ? value->as_bool()
               : fallback;
}

/// A non-empty string; nullopt for anything else (as the C# S helper).
std::optional<std::string> read_string(const JsonItem& root, std::string_view name) {
    const JsonItem* value = root[name];
    std::string text;
    if (value != nullptr && value->try_string(text) && !text.empty()) {
        return text;
    }
    return std::nullopt;
}

std::optional<int> read_int_member(const JsonItem& object, std::string_view name) {
    const JsonItem* value = object[name];
    int number = 0;
    if (value != nullptr && value->try_int(number)) {
        return number;
    }
    return std::nullopt;
}

bool is_true(const JsonItem* value) {
    return value != nullptr && value->kind() == JsonKind::True;
}

// ---- enums ------------------------------------------------------------------

struct EnumName {
    const char* name;
    int value;
};

constexpr std::array<EnumName, 3> k_game_kind{{
    {"none", static_cast<int>(formats::GameKind::None)},
    {"skynet", static_cast<int>(formats::GameKind::SkyNet)},
    {"futureshock", static_cast<int>(formats::GameKind::FutureShock)},
}};

constexpr std::array<EnumName, 2> k_gizmo{{
    {"translate", static_cast<int>(retroeng::editor::GizmoMode::Translate)},
    {"rotate", static_cast<int>(retroeng::editor::GizmoMode::Rotate)},
}};

constexpr std::array<EnumName, 6> k_place_kind{{
    {"prop", static_cast<int>(PlaceKind::Prop)},
    {"robot", static_cast<int>(PlaceKind::Robot)},
    {"pickup", static_cast<int>(PlaceKind::Pickup)},
    {"marker", static_cast<int>(PlaceKind::Marker)},
    {"light", static_cast<int>(PlaceKind::Light)},
    {"sprite", static_cast<int>(PlaceKind::Sprite)},
}};

constexpr std::array<EnumName, 2> k_asset_origin{{
    {"base", static_cast<int>(retroeng::editor::AssetOrigin::Base)},
    {"mod", static_cast<int>(retroeng::editor::AssetOrigin::Mod)},
}};

constexpr std::array<EnumName, 3> k_shadows{{
    {"off", static_cast<int>(retroeng::render::ShadowQuality::Off)},
    {"low", static_cast<int>(retroeng::render::ShadowQuality::Low)},
    {"high", static_cast<int>(retroeng::render::ShadowQuality::High)},
}};

constexpr std::array<EnumName, 4> k_anti_aliasing{{
    {"off", static_cast<int>(retroeng::render::AntiAliasing::Off)},
    {"fxaa", static_cast<int>(retroeng::render::AntiAliasing::Fxaa)},
    {"msaa2", static_cast<int>(retroeng::render::AntiAliasing::Msaa2)},
    {"msaa4", static_cast<int>(retroeng::render::AntiAliasing::Msaa4)},
}};

constexpr std::array<EnumName, 4> k_relief{{
    {"off", static_cast<int>(ReliefLevel::Off)},
    {"low", static_cast<int>(ReliefLevel::Low)},
    {"medium", static_cast<int>(ReliefLevel::Medium)},
    {"high", static_cast<int>(ReliefLevel::High)},
}};

constexpr std::array<EnumName, 3> k_particles{{
    {"off", static_cast<int>(ParticleLevel::Off)},
    {"low", static_cast<int>(ParticleLevel::Low)},
    {"high", static_cast<int>(ParticleLevel::High)},
}};

/// C# Enum.TryParse(ignoreCase: true) + Enum.IsDefined: a name in any case or a
/// whole number of a defined value; `fallback` otherwise.
template <typename T, std::size_t N>
T parse_named(const std::optional<std::string>& name, T fallback,
              const std::array<EnumName, N>& names) {
    if (!name.has_value()) {
        return fallback;
    }

    long long number = 0;
    if (parse_integer(*name, number)) {
        for (const EnumName& entry : names) {
            if (static_cast<long long>(entry.value) == number) {
                return static_cast<T>(entry.value);
            }
        }
        return fallback;
    }

    const std::string key = lower_ascii(trim(*name));
    for (const EnumName& entry : names) {
        if (key == entry.name) {
            return static_cast<T>(entry.value);
        }
    }
    return fallback;
}

/// C# Enum.ToString().ToLowerInvariant(): the member's name, or its number for a
/// value outside the enum.
template <typename T, std::size_t N>
std::string enum_name(T value, const std::array<EnumName, N>& names) {
    const int number = static_cast<int>(value);
    for (const EnumName& entry : names) {
        if (entry.value == number) {
            return entry.name;
        }
    }
    return std::to_string(number);
}

// ---- reading ----------------------------------------------------------------

// The "place" object; null when missing or broken.
EditorPlace read_place(const JsonItem& root) {
    EditorPlace place;
    const JsonItem* object = root["place"];
    if (object == nullptr || object->kind() != JsonKind::Object) {
        return place;
    }

    const std::optional<int> number = read_int_member(*object, "number");
    if (!number.has_value()) {
        return place;
    }

    formats::GameKind game = formats::GameKind::SkyNet;
    std::string game_name;
    const JsonItem* game_item = (*object)["game"];
    if (game_item != nullptr && game_item->try_string(game_name)) {
        game = parse_named(std::optional<std::string>(game_name),
                           formats::GameKind::SkyNet, k_game_kind);
    }

    std::optional<std::string> instance;
    std::string instance_name;
    const JsonItem* instance_item = (*object)["instance"];
    if (instance_item != nullptr && instance_item->try_string(instance_name)) {
        instance = instance_name;
    }

    std::optional<retroeng::Vec3> eye;
    const std::optional<float> x = number_member(*object, "x");
    const std::optional<float> y = number_member(*object, "y");
    const std::optional<float> z = number_member(*object, "z");
    if (x.has_value() && y.has_value() && z.has_value()) {
        eye = retroeng::Vec3(*x, *y, *z);
    }

    const float yaw = number_member(*object, "yaw").value_or(0.0f);
    const float pitch = std::clamp(number_member(*object, "pitch").value_or(0.0f),
                                   -EditorPrefs::max_pitch, EditorPrefs::max_pitch);

    place.game = game;
    place.number = *number;
    place.arena = is_true((*object)["arena"]);
    place.instance = std::move(instance);
    place.eye = eye;
    place.yaw = yaw;
    place.pitch = pitch;
    return place;
}

std::optional<EditorPlace> read_optional_place(const JsonItem& root) {
    const JsonItem* object = root["place"];
    if (object == nullptr || object->kind() != JsonKind::Object ||
        !read_int_member(*object, "number").has_value()) {
        return std::nullopt;
    }
    return read_place(root);
}

// The "window" object: its rectangle (sizes at least 1), its state and display;
// null when missing or broken.
std::optional<retroeng::editor::WindowState> read_window(const JsonItem& root) {
    const JsonItem* object = root["window"];
    if (object == nullptr || object->kind() != JsonKind::Object) {
        return std::nullopt;
    }

    const std::optional<int> x = read_int_member(*object, "x");
    const std::optional<int> y = read_int_member(*object, "y");
    const std::optional<int> width = read_int_member(*object, "width");
    const std::optional<int> height = read_int_member(*object, "height");
    if (!x.has_value() || !y.has_value() || !width.has_value() ||
        !height.has_value() || *width <= 0 || *height <= 0) {
        return std::nullopt;
    }

    std::optional<std::string> display;
    std::string display_name;
    const JsonItem* display_item = (*object)["display"];
    if (display_item != nullptr && display_item->try_string(display_name)) {
        display = display_name;
    }

    retroeng::editor::WindowState state;
    state.x = *x;
    state.y = *y;
    state.width = *width;
    state.height = *height;
    state.maximized = is_true((*object)["maximized"]);
    state.fullscreen = is_true((*object)["fullscreen"]);
    state.display = std::move(display);
    return state;
}

EditorPrefs read_prefs(const JsonItem& root) {
    EditorPrefs p;
    if (root.kind() != JsonKind::Object) {
        return p;
    }

    p.camera_speed = read_float(root, "cameraSpeed", p.camera_speed, 50.0f, 20000.0f);
    p.mouse_sensitivity =
        read_float(root, "mouseSensitivity", p.mouse_sensitivity, 0.1f, 10.0f);
    p.invert_y = read_bool(root, "invertY", p.invert_y);
    p.field_of_view = read_float(root, "fieldOfView", p.field_of_view, 30.0f, 120.0f);
    p.draw_distance = EditorPrefs::view_distance(read_float(
        root, "drawDistance", p.draw_distance, 0.0f, EditorPrefs::max_draw_distance));

    const std::optional<std::string> look = read_string(root, "defaultLook");
    p.default_look = look.has_value() && *look == "enhanced"
                         ? Look::Enhanced
                         : Look::Original;

    p.data_dir = read_string(root, "dataDir");
    p.mods_dir = read_string(root, "modsDir");
    p.ui_scale =
        read_float(root, "uiScale", p.ui_scale, EditorPrefs::min_ui_scale,
                   EditorPrefs::max_ui_scale);
    // A scale already kept with no flag: the user's (from before the flag).
    p.ui_scale_auto = root["uiScale"] == nullptr || read_bool(root, "uiScaleAuto", false);
    p.font_size = read_float(root, "fontSize", p.font_size, 8.0f, 40.0f);

    p.show_outliner = read_bool(root, "showOutliner", p.show_outliner);
    p.show_properties = read_bool(root, "showProperties", p.show_properties);
    p.show_log = read_bool(root, "showLog", p.show_log);
    p.show_place = read_bool(root, "showPlace", p.show_place);
    p.show_mission = read_bool(root, "showMission", p.show_mission);
    p.show_validation = read_bool(root, "showValidation", p.show_validation);
    p.show_assets = read_bool(root, "showAssets", p.show_assets);
    p.show_splash = read_bool(root, "showSplash", p.show_splash);
    p.show_inspect = read_bool(root, "showInspect", p.show_inspect);
    p.inspect_info = read_bool(root, "inspectInfo", p.inspect_info);
    p.inspect_robots = read_bool(root, "inspectRobots", p.inspect_robots);
    p.inspect_dead = read_bool(root, "inspectDead", p.inspect_dead);
    p.inspect_destructibles =
        read_bool(root, "inspectDestructibles", p.inspect_destructibles);
    p.inspect_triggers = read_bool(root, "inspectTriggers", p.inspect_triggers);
    p.inspect_distance = read_float(root, "inspectDistance", p.inspect_distance,
                                    EditorPrefs::min_inspect_distance,
                                    EditorPrefs::max_inspect_distance);

    p.autosave_minutes = static_cast<int>(read_float(
        root, "autosaveMinutes", static_cast<float>(p.autosave_minutes), 0.0f,
        static_cast<float>(EditorPrefs::max_autosave_minutes)));

    p.snap_grid = read_bool(root, "snapGrid", p.snap_grid);
    p.grid_size = static_cast<int>(read_float(
        root, "gridSize", static_cast<float>(p.grid_size), 1.0f, 4096.0f));
    p.snap_angle = read_bool(root, "snapAngle", p.snap_angle);
    p.angle_step = static_cast<int>(read_float(
        root, "angleStep", static_cast<float>(p.angle_step), 1.0f, 1024.0f));
    p.snap_floor = read_bool(root, "snapFloor", p.snap_floor);
    p.gizmo_local = read_bool(root, "gizmoLocal", p.gizmo_local);
    p.window = read_window(root);

    p.show_links = read_bool(root, "showLinks", p.show_links);
    p.show_markers = read_bool(root, "showMarkers", p.show_markers);
    p.show_lights = read_bool(root, "showLights", p.show_lights);
    p.show_sprites = read_bool(root, "showSprites", p.show_sprites);
    p.show_robots = read_bool(root, "showRobots", p.show_robots);
    p.show_effects = read_bool(root, "showEffects", p.show_effects);

    p.gizmo = parse_named(read_string(root, "gizmo"), p.gizmo, k_gizmo);
    p.place_tab = parse_named(read_string(root, "placeTab"), p.place_tab, k_place_kind);

    p.asset_kind = read_string(root, "assetKind");
    const std::optional<std::string> origin = read_string(root, "assetOrigin");
    p.asset_origin.reset();
    if (origin.has_value()) {
        p.asset_origin =
            parse_named(origin, retroeng::editor::AssetOrigin::Base, k_asset_origin);
    }
    p.asset_map_only = read_bool(root, "assetMapOnly", p.asset_map_only);
    p.asset_search = read_string(root, "assetSearch").value_or("");
    p.asset_thumb = read_float(root, "assetThumb", p.asset_thumb,
                               retroeng::editor::AssetsPanel::min_thumb,
                               retroeng::editor::AssetsPanel::max_thumb);

    p.save_mod.reset();
    const std::optional<std::string> save_mod = read_string(root, "saveMod");
    if (save_mod.has_value() && retroeng::ModOrder::is_name(*save_mod)) {
        p.save_mod = save_mod;
    }

    p.place = read_optional_place(root);
    p.mcp = read_bool(root, "mcp", p.mcp);
    p.mcp_port = static_cast<int>(read_float(
        root, "mcpPort", static_cast<float>(p.mcp_port), 0.0f, 65535.0f));

    p.shadows = parse_named(read_string(root, "shadows"), p.shadows, k_shadows);
    p.anti_aliasing =
        parse_named(read_string(root, "antiAliasing"), p.anti_aliasing, k_anti_aliasing);

    // Only the two budgets the game offers.
    const int budget = static_cast<int>(read_float(
        root, "lightBudget", static_cast<float>(p.light_budget), 0.0f,
        static_cast<float>(settings::MenuSettings::high_light_budget)));
    if (budget == settings::MenuSettings::low_light_budget ||
        budget == settings::MenuSettings::high_light_budget) {
        p.light_budget = budget;
    }

    p.ambient = static_cast<int>(read_float(
        root, "ambient", static_cast<float>(p.ambient),
        static_cast<float>(settings::MenuSettings::min_ambient),
        static_cast<float>(settings::MenuSettings::max_ambient)));
    p.ambient_occlusion = read_bool(root, "ambientOcclusion", p.ambient_occlusion);
    p.glow = read_bool(root, "glow", p.glow);
    p.relief = parse_named(read_string(root, "relief"), p.relief, k_relief);
    p.particles = parse_named(read_string(root, "particles"), p.particles, k_particles);

    const JsonItem* mods = root["mods"];
    if (mods != nullptr && mods->kind() == JsonKind::Array) {
        std::vector<std::string> names;
        for (const JsonPtr& item : mods->items()) {
            std::string name;
            if (item->try_string(name)) {
                names.push_back(std::move(name));
            }
        }
        p.mods = retroeng::ModOrder::clean(std::move(names));
    }

    const JsonItem* recent = root["recent"];
    if (recent != nullptr && recent->kind() == JsonKind::Array) {
        std::vector<int> numbers;
        for (const JsonPtr& item : recent->items()) {
            int number = 0;
            if (!item->try_int(number)) {
                continue;
            }
            if (std::find(numbers.begin(), numbers.end(), number) != numbers.end()) {
                continue;
            }
            numbers.push_back(number);
            if (numbers.size() >= static_cast<std::size_t>(EditorPrefs::max_recent)) {
                break;
            }
        }
        p.recent = std::move(numbers);
    }

    return p;
}

// ---- paths ------------------------------------------------------------------

/// The folder the editor's executable runs from (AppContext.BaseDirectory).
// TODO(port): the engine has no public equivalent; app_host.cpp and main.cpp
// each keep a private copy of this helper.
std::string executable_folder() {
#if defined(_WIN32)
    std::wstring buffer(MAX_PATH, L'\0');
    for (;;) {
        const DWORD length = GetModuleFileNameW(
            nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
        if (length == 0) {
            break;
        }
        if (length < buffer.size()) {
            buffer.resize(length);
            return std::filesystem::path(buffer).parent_path().u8string();
        }
        buffer.resize(buffer.size() * 2);
    }
#elif defined(__linux__)
    std::error_code link_error;
    const std::filesystem::path self =
        std::filesystem::read_symlink("/proc/self/exe", link_error);
    if (!link_error && !self.empty()) {
        return self.parent_path().u8string();
    }
#endif
    std::error_code error;
    const std::filesystem::path current = std::filesystem::current_path(error);
    return error ? std::string() : current.u8string();
}

}  // namespace

EditorPrefs::EditorPrefs() : gizmo(retroeng::editor::GizmoMode::Translate) {}

bool EditorPrefs::follow_system_scale(float system_scale) {
    if (!ui_scale_auto) {
        return false;
    }

    const float scale = std::isfinite(system_scale) && system_scale > 0.0f
                            ? std::clamp(system_scale, min_ui_scale, max_ui_scale)
                            : 1.0f;
    if (scale == ui_scale && font_size == default_font_size) {
        return false;
    }

    ui_scale = scale;
    font_size = default_font_size;
    return true;
}

void EditorPrefs::reset_to_system_scale(float system_scale) {
    ui_scale_auto = true;
    (void)follow_system_scale(system_scale);
}

void EditorPrefs::apply_to(settings::MenuSettings& s) const {
    s.shadows = shadows;
    s.anti_aliasing = anti_aliasing;
    s.light_budget = light_budget;
    s.ambient = ambient;
    s.ambient_occlusion = ambient_occlusion;
    s.glow = glow;
    s.relief = relief;
    s.particles = particles;
}

std::string EditorPrefs::default_path() {
    return retroeng::path_join(storage::user_folder(), file_name);
}

void EditorPrefs::move_beside_settings() {
    // The layout's name beside the preferences (EditorLayout's layout_path_of).
    constexpr const char* layout_name = "SkyNetEdit.imgui.ini";
    using retroeng::CacheFile;
    using retroeng::CacheMigration;

    const std::string user = storage::user_folder();
    const std::string to = default_path();
    const std::string to_layout = retroeng::path_join(user, layout_name);
    for (const std::string& dir :
         {executable_folder(), storage::cache_folder()}) {
        CacheMigration::move(retroeng::path_join(dir, file_name), to,
                             CacheFile::personal);
        CacheMigration::move(retroeng::path_join(dir, layout_name), to_layout,
                             CacheFile::personal);
    }

    std::error_code error;
    std::filesystem::create_directories(std::filesystem::u8path(user), error);
    if (error) {
        retroeng::Log::warn("Edit", "The editor's settings folder cannot be made (" +
                                        error.message() + ")");
    }
}

EditorPrefs EditorPrefs::reset() const {
    EditorPrefs p;
    p.window = window;
    p.recent = recent;
    p.place = place;
    p.data_dir = data_dir;
    p.mods_dir = mods_dir;
    p.mods = mods;
    p.show_outliner = show_outliner;
    p.show_properties = show_properties;
    p.show_log = show_log;
    p.show_place = show_place;
    p.show_mission = show_mission;
    p.show_validation = show_validation;
    p.show_assets = show_assets;
    return p;
}

void EditorPrefs::opened(int mission) {
    recent.erase(std::remove(recent.begin(), recent.end(), mission), recent.end());
    recent.insert(recent.begin(), mission);
    if (recent.size() > static_cast<std::size_t>(max_recent)) {
        recent.resize(static_cast<std::size_t>(max_recent));
    }
}

EditorPrefs EditorPrefs::load(const std::string& path) {
    if (!retroeng::file_exists(path)) {
        return EditorPrefs();
    }

    try {
        const std::string text = retroeng::read_text_file(path);
        return read_prefs(JsonItem::parse(text));
    } catch (const std::exception& e) {
        retroeng::Log::warn(
            "Edit", path + " does not read (" + e.what() + "): the default preferences");
        return EditorPrefs();
    }
}

float EditorPrefs::view_distance(float units) {
    return units <= 0.0f ? 0.0f : std::clamp(units, min_draw_distance, max_draw_distance);
}

std::optional<EditorPrefs> EditorPrefs::with(const std::string& name,
                                             const std::string& value,
                                             std::optional<std::string>& error) const {
    error.reset();
    const JsonItem root = JsonItem::parse(to_json());
    if (root[name] == nullptr) {
        std::string keys;
        for (const JsonMember& member : root.members()) {
            if (!keys.empty()) {
                keys += ", ";
            }
            keys += member.first;
        }
        error = "no preference \"" + name + "\" (one of " + keys + ")";
        return std::nullopt;
    }

    JsonItem replacement;
    try {
        replacement = JsonItem::parse(value);
    } catch (const JsonDataException&) {
        // A bare word: a string ("enhanced", "rotate").
        replacement = JsonItem::string_value(value);
    }

    JsonItem updated = JsonItem::new_object();
    for (const JsonMember& member : root.members()) {
        if (std::string_view(member.first) == name) {
            updated.add(member.first, replacement);
        } else {
            updated.add(member.first, *member.second);
        }
    }
    return read_prefs(updated);
}

std::optional<std::string> EditorPrefs::get(const std::string& name) const {
    const JsonItem root = JsonItem::parse(to_json());
    const JsonItem* value = root[name];
    if (value == nullptr) {
        return std::nullopt;
    }
    return value->to_string();
}

bool EditorPrefs::save(const std::string& path) const {
    try {
        retroeng::write_text_file(path, to_json());
        return true;
    } catch (const retroeng::IoError& e) {
        retroeng::Log::warn("Edit", path + " cannot be written (" + e.what() + ")");
        return false;
    }
}

std::string EditorPrefs::to_json() const {
    JsonWriter w(true, "\n");
    w.write_start_object();
    w.write_number("cameraSpeed", static_cast<double>(camera_speed));
    w.write_number("mouseSensitivity", static_cast<double>(mouse_sensitivity));
    w.write_boolean("invertY", invert_y);
    w.write_number("fieldOfView", static_cast<double>(field_of_view));
    w.write_number("drawDistance", static_cast<double>(draw_distance));
    w.write_string("defaultLook",
                   default_look == Look::Enhanced ? "enhanced" : "original");
    if (data_dir.has_value()) {
        w.write_string("dataDir", *data_dir);
    } else {
        w.write_null("dataDir");
    }
    if (mods_dir.has_value()) {
        w.write_string("modsDir", *mods_dir);
    } else {
        w.write_null("modsDir");
    }
    w.write_number("uiScale", static_cast<double>(ui_scale));
    w.write_number("fontSize", static_cast<double>(font_size));
    w.write_boolean("uiScaleAuto", ui_scale_auto);
    w.write_boolean("showOutliner", show_outliner);
    w.write_boolean("showProperties", show_properties);
    w.write_boolean("showLog", show_log);
    w.write_boolean("showPlace", show_place);
    w.write_boolean("showMission", show_mission);
    w.write_boolean("showValidation", show_validation);
    w.write_boolean("showAssets", show_assets);
    w.write_boolean("showInspect", show_inspect);
    w.write_boolean("inspectInfo", inspect_info);
    w.write_boolean("inspectRobots", inspect_robots);
    w.write_boolean("inspectDead", inspect_dead);
    w.write_boolean("inspectDestructibles", inspect_destructibles);
    w.write_boolean("inspectTriggers", inspect_triggers);
    w.write_number("inspectDistance", static_cast<double>(inspect_distance));
    w.write_boolean("snapGrid", snap_grid);
    w.write_number("gridSize", grid_size);
    w.write_number("autosaveMinutes", autosave_minutes);
    w.write_boolean("snapAngle", snap_angle);
    w.write_number("angleStep", angle_step);
    w.write_boolean("snapFloor", snap_floor);
    w.write_boolean("gizmoLocal", gizmo_local);
    w.write_boolean("showLinks", show_links);
    w.write_boolean("showMarkers", show_markers);
    w.write_boolean("showLights", show_lights);
    w.write_boolean("showSprites", show_sprites);
    w.write_boolean("showRobots", show_robots);
    w.write_boolean("showEffects", show_effects);
    w.write_string("gizmo", enum_name(gizmo, k_gizmo));
    w.write_string("placeTab", enum_name(place_tab, k_place_kind));
    if (asset_kind.has_value()) {
        w.write_string("assetKind", *asset_kind);
    } else {
        w.write_null("assetKind");
    }
    if (asset_origin.has_value()) {
        w.write_string("assetOrigin", enum_name(*asset_origin, k_asset_origin));
    } else {
        w.write_null("assetOrigin");
    }
    w.write_boolean("assetMapOnly", asset_map_only);
    w.write_string("assetSearch", asset_search);
    w.write_number("assetThumb", static_cast<double>(asset_thumb));
    if (save_mod.has_value()) {
        w.write_string("saveMod", *save_mod);
    } else {
        w.write_null("saveMod");
    }
    w.write_boolean("mcp", mcp);
    w.write_boolean("showSplash", show_splash);
    w.write_number("mcpPort", mcp_port);
    w.write_string("shadows", enum_name(shadows, k_shadows));
    w.write_string("antiAliasing", enum_name(anti_aliasing, k_anti_aliasing));
    w.write_number("lightBudget", light_budget);
    w.write_number("ambient", ambient);
    w.write_boolean("ambientOcclusion", ambient_occlusion);
    w.write_boolean("glow", glow);
    w.write_string("relief", enum_name(relief, k_relief));
    w.write_string("particles", enum_name(particles, k_particles));

    if (place.has_value()) {
        w.write_property_name("place");
        w.write_start_object();
        w.write_string("game", enum_name(place->game, k_game_kind));
        w.write_number("number", place->number);
        w.write_boolean("arena", place->arena);
        if (place->instance.has_value()) {
            w.write_string("instance", *place->instance);
        } else {
            w.write_null("instance");
        }
        if (place->eye.has_value()) {
            w.write_number("x", static_cast<double>(place->eye->x));
            w.write_number("y", static_cast<double>(place->eye->y));
            w.write_number("z", static_cast<double>(place->eye->z));
            w.write_number("yaw", static_cast<double>(place->yaw));
            w.write_number("pitch", static_cast<double>(place->pitch));
        }
        w.write_end_object();
    }

    if (window.has_value()) {
        w.write_property_name("window");
        w.write_start_object();
        w.write_number("x", window->x);
        w.write_number("y", window->y);
        w.write_number("width", window->width);
        w.write_number("height", window->height);
        w.write_boolean("maximized", window->maximized);
        w.write_boolean("fullscreen", window->fullscreen);
        if (window->display.has_value()) {
            w.write_string("display", *window->display);
        } else {
            w.write_null("display");
        }
        w.write_end_object();
    }

    w.write_property_name("mods");
    w.write_start_array();
    for (const std::string& mod : mods) {
        w.write_string_value(mod);
    }
    w.write_end_array();

    w.write_property_name("recent");
    w.write_start_array();
    for (int mission : recent) {
        w.write_number_value(mission);
    }
    w.write_end_array();

    w.write_end_object();
    return w.take_text();
}

}  // namespace skynet::editor
