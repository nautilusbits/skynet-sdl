#pragma once

// Port of SkyNet.Edit/EditorApp(.cs and its partials): the editor's window: one
// mission's world, one instance's level drawn at a time (robots static, nothing
// ticks), a fly camera and the Dear ImGui panels. A frame loop of its own: the
// game's fixed-tick loop and modes stay in the game's app.
//
//   draw -> a view target the camera is drawn into
//   present_no_scene -> panels: the Viewport window shows the target's picture
//
// The parts own their state; EditorApp makes them, joins them and keeps the
// order they run in:
//
//   EditorWindow   window, renderer, ImGui
//   EditorSession  data set, mission or arena, document
//   ShownLevel     the level in the view    MissionOpener  opens, shows, rebuilds
//   EditorCamera, Viewport, Selection, ViewChoices, PrefsFile, SaveSlot
//   panels, tools, viewers, MCP: over those

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "retroeng/core/command_registry.h"
#include "retroeng/platform/input.h"
#include "editor/about_window.h"
#include "editor/autosave.h"
#include "editor/box_select.h"
#include "editor/capture_clock.h"
#include "editor/detail_widgets.h"
#include "editor/details_panel.h"
#include "editor/editor_assets.h"
#include "editor/editor_camera.h"
#include "editor/editor_effects.h"
#include "editor/editor_layout.h"
#include "editor/editor_options.h"
#include "editor/editor_session.h"
#include "editor/editor_tables.h"
#include "editor/editor_viewers.h"
#include "editor/editor_window.h"
#include "editor/entity_commands.h"
#include "editor/help_window.h"
#include "editor/inspect_model.h"
#include "editor/inspect_window.h"
#include "editor/level_terrain.h"
#include "editor/link_lines.h"
#include "editor/log_panel.h"
#include "editor/main_menu.h"
#include "editor/marker_boxes.h"
#include "editor/mcp_calls.h"
#include "editor/mcp_entity_edits.h"
#include "editor/mcp_entity_tools.h"
#include "editor/mcp_graph_tools.h"
#include "editor/mcp_mission_tools.h"
#include "editor/mcp_play_test.h"
#include "editor/mcp_service.h"
#include "editor/mcp_session_tools.h"
#include "editor/mcp_shots.h"
#include "editor/mcp_table_tools.h"
#include "editor/mcp_terrain_tools.h"
#include "editor/mcp_tools.h"
#include "editor/mission_browser.h"
#include "editor/mission_opener.h"
#include "editor/mission_panel.h"
#include "editor/mission_save.h"
#include "editor/mod_mounts.h"
#include "editor/model_section.h"
#include "editor/model_viewer_host.h"
#include "editor/mods_window.h"
#include "editor/new_map_windows.h"
#include "editor/outliner_panel.h"
#include "editor/place_drag.h"
#include "editor/place_keeper.h"
#include "editor/place_panel.h"
#include "editor/play_menu.h"
#include "editor/play_test_runner.h"
#include "editor/preferences_window.h"
#include "editor/prefs_file.h"
#include "editor/prefs_sync.h"
#include "editor/preview_player.h"
#include "editor/robot_type_section.h"
#include "editor/save_as_window.h"
#include "editor/save_slot.h"
#include "editor/script_runner.h"
#include "editor/selection.h"
#include "editor/selection_edits.h"
#include "editor/selection_outlines.h"
#include "editor/shortcuts.h"
#include "editor/shown_level.h"
#include "editor/sound_viewer_host.h"
#include "editor/sprite_viewer_host.h"
#include "editor/status_bar.h"
#include "editor/terrain_panel.h"
#include "editor/terrain_tools.h"
#include "editor/transform_tool.h"
#include "editor/trigger_graph_panel.h"
#include "editor/trigger_section.h"
#include "editor/unsaved_prompt.h"
#include "editor/validation_panel.h"
#include "editor/view_choices.h"
#include "editor/view_click.h"
#include "editor/view_clicks.h"
#include "editor/view_menu.h"
#include "editor/view_picker.h"
#include "editor/viewport.h"
#include "editor/window_reveal.h"
#include "formats/game_data.h"

namespace retroeng {
class LogRing;
}
namespace retroeng::render {
struct View;
}

namespace skynet::editor {

/// The editor's window and its frame loop.
class EditorApp {
public:
    /// `blocks`: the data set's baked map blocks (may be null: maps bake from
    /// the raw files); the app owns it and replaces it when the data set
    /// switches.
    EditorApp(const EditorOptions& options, formats::GameData& data,
              std::unique_ptr<baking::BlockStore> blocks,
              retroeng::LogRing& ring, EditorPrefs prefs,
              std::optional<std::string> prefs_path, std::string mods_dir,
              std::vector<std::string> system_mods,
              std::unique_ptr<SplashScreen> splash = nullptr);
    ~EditorApp();

    EditorApp(const EditorApp&) = delete;
    EditorApp& operator=(const EditorApp&) = delete;

    /// The window's loop until it is closed (or --frames runs out): the exit
    /// code.
    int run();

    /// --check-missions: every mission opened, each instance shown and drawn
    /// once; the errors are counted by the log.
    int check_missions();

    /// --check-ids: every panel and window drawn, an ImGui ID conflict failing.
    int check_ids();

    /// --cycle-missions: the missions opened in turn, a leak of a texture or a
    /// mesh failing.
    int cycle_missions(const std::vector<int>& missions);

private:
    // ---- start and stop ------------------------------------------------------

    /// What the parts tell each other (a level released, a document opened).
    void join_parts();
    /// The GPU resources made before the level's.
    void make_resources();
    void register_commands();
    /// What the command line opens, selects, arms, moves and previews.
    bool open_start();
    bool select_and_fly(int key);
    bool move_entity(const MoveEntity& move);
    /// On exit: the editor's state, where it is and the main window's placement
    /// (a shown window) into the preferences, written (with a preferences
    /// file).
    void keep_window();

    // ---- the frame -----------------------------------------------------------

    /// One frame of `seconds`; false: the run fails (--click found nothing).
    bool frame(float seconds, const std::optional<std::string>& screenshot,
               const std::optional<std::string>& window_screenshot);
    /// The 3D view of the shown level into the view target, then present.
    void draw(const std::optional<std::string>& screenshot,
              const std::optional<std::string>& window_screenshot);
    /// The shown level and what is drawn over it; the sky's colour.
    retroeng::Vec4 draw_level(float pixel);
    /// The camera drawn into the view target at the area's size; then the
    /// window with no scene of its own (the panels show the target's picture).
    void present(const retroeng::render::View& camera,
                 const retroeng::Vec4& sky,
                 const std::optional<std::string>& screenshot,
                 const std::optional<std::string>& window_shot);
    /// The view's picture just presented, to a file.
    void save_view(const std::string& path);

    /// The ImGui build callback: the menu bar, the panels, the dock space.
    void panels();
    /// The panels' default places between the bars.
    void dock_panels(float top, float bottom);
    /// The windows: Open Mission, Open Arena, Mods, Preferences, Keys, About,
    /// Save As, and the unsaved-edits question.
    void windows();

    // ---- what the parts stand on ---------------------------------------------

    EditorOptions options_;
    EditorWindow window_;
    WindowReveal reveal_;
    CaptureClock capture_;
    PrefsFile prefs_file_;
    EditorPrefs& prefs_;
    SaveSlot save_slot_;
    ModMounts mods_;
    ViewChoices view_;
    /// The editor's commands: the tables', the assets', edit.undo/edit.redo and
    /// model.gltf.
    retroeng::commands::CommandRegistry commands_;
    EditorSession session_;
    ShownLevel shown_;
    Viewport viewport_;
    EditorCamera camera_;
    Selection selection_;
    ViewClick click_;
    EditorLayout layout_;

    // ---- opening and saving --------------------------------------------------

    PlaceKeeper place_keeper_;
    MissionOpener opener_;
    LevelTerrain terrain_;
    /// The tables before the Effect editor's window and the assets: it is over
    /// their grid, so it goes first.
    EditorTables tables_;
    EditorEffects effects_;
    MissionSave save_;
    Autosave autosave_;
    SaveAsWindow save_as_;
    UnsavedPrompt prompt_;
    MissionBrowser missions_;
    ModsWindow mods_window_;
    NewMapWindows new_maps_;

    // ---- the assets and their viewers ----------------------------------------

    EditorAssets assets_;
    ModelViewerHost model_host_;
    SoundViewerHost sound_host_;
    SpriteViewerHost sprite_host_;
    EditorViewers viewers_;

    // ---- the view's tools ----------------------------------------------------

    ViewPicker picker_;
    SelectionEdits edits_;
    TransformTool transform_;
    BoxSelect box_select_;
    SelectionOutlines outlines_;
    MarkerBoxes markers_;
    LinkLines links_;
    PlaceDrag place_drag_;
    TerrainTools terrain_tools_;

    // ---- the panels ----------------------------------------------------------

    TriggerGraphPanel graph_;
    OutlinerPanel outliner_;
    DetailWidgets detail_widgets_;
    RobotTypeSection robot_section_;
    ModelSection model_section_;
    EntityCommands entity_commands_;
    TriggerSection trigger_section_;
    DetailsPanel details_;
    PlacePanel place_;
    MissionPanel mission_panel_;
    ValidationPanel validation_;
    TerrainPanel terrain_panel_;
    LogPanel log_;
    StatusBar status_bar_;
    ViewClicks view_clicks_;

    // ---- play and preview ----------------------------------------------------

    /// Play > Inspect: the preview's debug lines and labels.
    InspectModel inspect_;
    InspectWindow inspect_window_;
    PreviewPlayer preview_;
    PlayTestRunner play_test_;
    PlayMenu play_menu_;

    // ---- the menus and windows -----------------------------------------------

    PrefsSync prefs_sync_;
    PreferencesWindow preferences_;
    HelpWindow help_window_;
    AboutWindow about_;
    ViewMenu view_menu_;
    Shortcuts shortcuts_;
    MainMenu main_menu_;

    // ---- MCP and scripts -----------------------------------------------------

    McpPlayTest mcp_play_;
    McpShots mcp_shots_;
    McpCalls mcp_calls_;
    McpSessionTools mcp_session_;
    McpMissionTools mcp_missions_;
    McpEntityTools mcp_entities_;
    McpEntityEdits mcp_entity_edits_;
    McpGraphTools mcp_graph_;
    McpTableTools mcp_tables_;
    McpTerrainTools mcp_terrain_;
    McpTools mcp_tools_;
    McpService mcp_;
    ScriptRunner script_;

    retroeng::platform::Input input_;
    std::int64_t last_frame_ns_ = 0;
    float fps_ = 0.0f;
};

}  // namespace skynet::editor
