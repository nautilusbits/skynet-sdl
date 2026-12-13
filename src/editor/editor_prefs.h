#pragma once

// Port of SkyNet.Edit/EditorPrefs.cs: where the editor was when it closed
// (EditorPlace: the game and mission, its arena and instance, the camera) and
// the editor's preferences (Settings, the View menu, the toolbar and panels, and
// the game's ENHANCED OPTIONS), kept in SkyNetEdit.json beside the executable:
// read at start, written a moment after a change and on exit; the command line
// overrides them for its run.

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "retroeng/core/math.h"
#include "retroeng/editor/asset_browser.h"
#include "retroeng/editor/assets_panel.h"
#include "retroeng/editor/window_layout.h"
#include "retroeng/render/shading.h"
#include "retroeng/render/shadow_cascades.h"
#include "editor/place_palette.h"
#include "formats/game_data.h"
#include "core/look.h"
#include "core/options.h"

// menu_settings.h pulls SDL in (through renderer.h); only a reference to the
// type is needed here, so its declaration is enough.
namespace skynet::settings {
struct MenuSettings;
}  // namespace skynet::settings

namespace retroeng::editor {

// GizmoMode's definition (retroeng/editor/transform_gizmo.h) pulls SDL in, which
// the editor core keeps clear of, so only the fixed-underlying-type declaration
// is made here. The default (Translate) is set by EditorPrefs' constructor.
enum class GizmoMode : std::uint8_t;

}  // namespace retroeng::editor

namespace skynet::editor {

/// Where the editor was when it closed: the mission (or arena) open, the
/// instance it showed and the camera.
struct EditorPlace {
    // The C# record has no default; SkyNet is what a broken "game" falls back to.
    formats::GameKind game = formats::GameKind::SkyNet;
    int number = 0;
    bool arena = false;
    std::optional<std::string> instance;
    std::optional<retroeng::Vec3> eye;
    float yaw = 0.0f;
    float pitch = 0.0f;
};

/// The editor's preferences (Settings window, View menu, toolbar, panels), kept
/// in SkyNetEdit.json beside the game's settings file.
class EditorPrefs {
public:
    static constexpr const char* file_name = "SkyNetEdit.json";
    static constexpr int max_recent = 8;

    EditorPrefs();

    // ---- settings -----------------------------------------------------------

    /// The fly camera's speed in world units a second (Shift: four times).
    float camera_speed = 1500.0f;
    /// The look's speed, a multiple of 0.004 radian a pixel.
    float mouse_sensitivity = 1.0f;
    bool invert_y = false;
    /// The vertical field of view in degrees.
    float field_of_view = 70.0f;
    /// The view's far clip in world units (the game's far command); 0: the map's.
    float draw_distance = 0.0f;

    /// The view distance's range in world units (RENDER DETAIL's nearest is 1176).
    static constexpr float min_draw_distance = 500.0f;
    static constexpr float max_draw_distance = 100000.0f;

    /// Minutes between autosaves of an unsaved document; 0: off.
    int autosave_minutes = 3;
    static constexpr int max_autosave_minutes = 60;

    Look default_look = Look::Original;
    /// The game's data folder; nullopt: SKYNET_DATA, else the usual places.
    std::optional<std::string> data_dir;
    /// The mods folder; nullopt: mods/ beside the editor.
    std::optional<std::string> mods_dir;

    static constexpr float default_font_size = 13.0f;
    static constexpr float min_ui_scale = 0.5f;
    static constexpr float max_ui_scale = 3.0f;
    /// The panels' scale (the main font's and the style's sizes).
    float ui_scale = 1.0f;
    /// The panels' font size in points at scale 1.
    float font_size = default_font_size;
    /// The scale follows the system's (the display the window is on); false once
    /// the user sets it by hand. A file without a uiScale (the first start) is
    /// automatic.
    bool ui_scale_auto = true;

    /// The system's scale taken (at the default font size) when the scale is
    /// automatic; true when that changed a preference.
    bool follow_system_scale(float system_scale);
    /// Settings' Reset to system: the scale automatic again, the system's taken.
    void reset_to_system_scale(float system_scale);

    /// The mods enabled, in load order (later wins).
    std::vector<std::string> mods;
    /// The missions opened last, newest first.
    std::vector<int> recent;

    // ---- panels -------------------------------------------------------------

    bool show_outliner = true;
    bool show_properties = true;
    bool show_log = true;
    bool show_place = true;
    bool show_mission = false;
    bool show_validation = false;
    /// Whether the Assets panel is up (View > Assets, or a command for this
    /// run).
    bool show_assets = false;

    /// The start-up splash (title art, version, loading status); automated runs
    /// skip it.
    bool show_splash = true;

    // ---- Play > Preview's Inspect overlay ----------------------------------

    bool show_inspect = false;
    bool inspect_info = true;
    bool inspect_robots = true;
    bool inspect_dead = false;
    bool inspect_destructibles = false;
    bool inspect_triggers = false;
    /// Labels farther from the soldier are left out (world units).
    float inspect_distance = 4000.0f;
    static constexpr float min_inspect_distance = 100.0f;
    static constexpr float max_inspect_distance = 20000.0f;

    /// The grid sizes offered (DOS units).
    static constexpr std::array<int, 8> grid_sizes{{8, 16, 32, 64, 128, 256, 512, 1024}};
    /// The angle steps offered (11-bit units, 2048 a turn).
    static constexpr std::array<int, 6> angle_steps{{16, 32, 64, 128, 256, 512}};

    bool snap_grid = false;
    /// The move grid in DOS units.
    int grid_size = 64;
    bool snap_angle = false;
    /// The angle step in 11-bit units.
    int angle_step = 128;
    bool snap_floor = false;
    /// The gizmo on the entity's own axes (else the world's).
    bool gizmo_local = false;
    /// The main window's placement when it last closed; nullopt: centred.
    std::optional<retroeng::editor::WindowState> window;

    // ---- View menu: what the viewport draws --------------------------------

    bool show_links = true;
    bool show_markers = true;
    bool show_lights = true;
    bool show_sprites = true;
    bool show_robots = true;
    /// The enhanced look's lamp-post pools, flames and particles.
    bool show_effects = true;

    /// The toolbar's gizmo (W move, E rotate). Translate is set by the
    /// constructor (its definition is not in this header).
    retroeng::editor::GizmoMode gizmo;
    /// The Place panel's tab.
    PlaceKind place_tab = PlaceKind::Robot;

    // ---- the Assets panel's filters (kind nullopt: the first) --------------

    std::optional<std::string> asset_kind;
    std::optional<retroeng::editor::AssetOrigin> asset_origin;
    bool asset_map_only = false;
    std::string asset_search;
    /// The thumbnail edge in pixels (the panel's slider and Ctrl+wheel).
    float asset_thumb = retroeng::editor::AssetsPanel::default_thumb;
    /// The folder mod a plain Save writes to; nullopt: the last enabled folder mod.
    std::optional<std::string> save_mod;

    /// Where the editor was when it closed; nullopt: mission 1 from its start.
    std::optional<EditorPlace> place;

    /// The MCP port when nothing else names one (fixed, so an agent's config
    /// keeps working).
    static constexpr int default_mcp_port = 47800;
    /// AI agents drive the editor over MCP (localhost only); off by default.
    bool mcp = false;
    /// The MCP server's port (0: any free one).
    int mcp_port = default_mcp_port;

    // ---- the game's ENHANCED OPTIONS (its defaults) ------------------------

    retroeng::render::ShadowQuality shadows = retroeng::render::ShadowQuality::High;
    retroeng::render::AntiAliasing anti_aliasing = retroeng::render::AntiAliasing::Fxaa;
    /// MenuSettings::low_light_budget (64) or high_light_budget (256).
    int light_budget = 256;
    /// In % (MenuSettings::min_ambient 50 .. max_ambient 200).
    int ambient = 100;
    bool ambient_occlusion = true;
    bool glow = true;
    ReliefLevel relief = ReliefLevel::Low;
    ParticleLevel particles = ParticleLevel::High;

    /// Puts the ENHANCED OPTIONS onto `s` (the look's settings the view renders
    /// with).
    void apply_to(settings::MenuSettings& s) const;

    /// SkyNetEdit.json beside the game's settings file
    /// (storage::user_folder; the layout beside it:
    /// SkyNetEdit.imgui.ini).
    static std::string default_path();

    /// Moves the preferences and layout an older build kept beside the exe
    /// or in the cache to beside the settings (CacheMigration::move: the
    /// newer copy wins).
    static void move_beside_settings();

    /// Settings > Reset settings: every setting back to its default. Kept: the
    /// layout (the window's place, the panels shown), the history (recent
    /// missions, where the editor was) and what the editor needs to start (the
    /// data and mods folders, the mods enabled).
    EditorPrefs reset() const;

    /// Puts `mission` first in the recent list.
    void opened(int mission);

    /// The preferences in `path`; defaults where it is missing or does not read
    /// (logged), and for every value out of range.
    static EditorPrefs load(const std::string& path);

    /// The camera's pitch limit in radians (the fly camera's).
    static constexpr float max_pitch = 1.55f;

    /// `units` as a view distance: 0 or less the map's own (0), else within the
    /// range.
    static float view_distance(float units);

    /// These preferences with `name` (its key in the file, e.g. "showRobots")
    /// set to `value` (JSON, or a bare word as a string), read back as the file
    /// would be; nullopt with the reason in `error` for an unknown name.
    std::optional<EditorPrefs> with(const std::string& name, const std::string& value,
                                    std::optional<std::string>& error) const;

    /// The value of `name` as the file holds it; nullopt: no such preference.
    std::optional<std::string> get(const std::string& name) const;

    /// Writes the preferences to `path`; false (logged) when it cannot be
    /// written.
    bool save(const std::string& path) const;

    /// The file's text: indented JSON, UTF-8.
    std::string to_json() const;
};

}  // namespace skynet::editor
