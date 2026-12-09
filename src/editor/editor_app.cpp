#include "editor/editor_app.h"

#include <utility>

#include "retroeng/core/log.h"
#include "retroeng/editor/imgui_host.h"
#include "retroeng/editor/window_tracker.h"
#include "retroeng/render/gpu_backend.h"
#include "retroeng/render/renderer.h"
#include "editor/editor_clock.h"
#include "editor/splash_screen.h"
#include "world/baking/block_store.h"

namespace skynet::editor {

EditorApp::EditorApp(const EditorOptions& options, formats::GameData& data,
                     std::unique_ptr<baking::BlockStore> blocks,
                     retroeng::LogRing& ring, EditorPrefs prefs,
                     std::optional<std::string> prefs_path,
                     std::string mods_dir, std::vector<std::string> system_mods,
                     std::unique_ptr<SplashScreen> splash)
    : options_(options),
      reveal_(options_, window_, std::move(splash)),
      capture_(options_),
      prefs_file_(std::move(prefs), std::move(prefs_path)),
      prefs_(prefs_file_.prefs()),
      save_slot_(std::move(mods_dir), std::move(system_mods)),
      mods_(options_, prefs_, prefs_file_, save_slot_),
      session_(data, std::move(blocks)),
      shown_(session_, window_, prefs_, view_, reveal_),
      viewport_(options_, window_),
      camera_(prefs_),
      selection_(session_, shown_),
      layout_(options_, window_, prefs_, prefs_file_),
      place_keeper_(options_, session_, shown_, camera_, prefs_file_),
      opener_(session_, shown_, camera_, selection_, prefs_file_, save_slot_,
              window_, reveal_, place_keeper_),
      terrain_(session_, shown_, window_),
      tables_(session_, save_slot_, mods_, layout_, effects_, commands_),
      effects_(session_, window_, mods_, commands_),
      save_(session_, save_slot_, tables_, terrain_, mods_),
      autosave_(session_, save_slot_, terrain_, prefs_),
      save_as_(window_, save_slot_, save_),
      prompt_(session_, save_slot_, opener_, save_),
      missions_(session_, prompt_),
      mods_window_(options_, session_, prefs_, prefs_file_, save_slot_,
                   prompt_),
      new_maps_(session_, save_slot_, save_as_, mods_, opener_, prompt_,
                missions_),
      assets_(options_, session_, shown_, window_, layout_, prefs_, prefs_file_,
              save_slot_, mods_, viewers_, tables_, commands_),
      model_host_(session_, save_slot_, mods_, view_, opener_, window_, assets_,
                  viewers_, commands_),
      sound_host_(session_, save_slot_, mods_, window_, tables_, assets_,
                  viewers_, commands_),
      sprite_host_(session_, selection_, save_slot_, mods_, opener_, window_,
                   tables_, assets_, commands_),
      viewers_(options_, session_, window_, model_host_, sound_host_,
               sprite_host_),
      picker_(shown_, terrain_, camera_, viewport_, prefs_),
      edits_(session_, shown_, selection_, picker_, viewport_, prefs_),
      transform_(session_, selection_, edits_, picker_, camera_, viewport_,
                 window_, prefs_, prefs_file_),
      box_select_(shown_, selection_, camera_, viewport_, click_, transform_,
                  terrain_),
      outlines_(shown_, selection_, window_),
      markers_(shown_, window_, view_),
      links_(session_, shown_, selection_, window_, view_),
      place_drag_(session_, shown_, selection_, picker_, viewport_, window_),
      terrain_tools_(terrain_, picker_, viewport_),
      graph_(session_, shown_, selection_, camera_, opener_),
      outliner_(session_, shown_, selection_, opener_, layout_, graph_),
      robot_section_(session_, tables_, detail_widgets_),
      model_section_(session_, window_, view_, save_slot_, opener_, tables_,
                     model_host_),
      entity_commands_(session_, shown_, selection_, assets_, model_section_),
      trigger_section_(session_, shown_, selection_, click_, transform_),
      details_(session_, shown_, selection_, layout_, assets_, detail_widgets_,
               robot_section_, model_section_, graph_, trigger_section_),
      place_(session_, shown_, selection_, layout_, picker_, viewport_, click_,
             edits_, place_drag_, prefs_, assets_, outliner_,
             prefs_file_.path()),
      mission_panel_(session_, shown_, selection_, opener_, layout_),
      validation_(session_, shown_, selection_, opener_, layout_),
      terrain_panel_(session_, shown_, window_, layout_, terrain_,
                     terrain_tools_),
      log_(ring, layout_),
      status_bar_(session_, shown_, selection_, camera_, view_, ring),
      view_clicks_(options_, shown_, selection_, camera_, viewport_, layout_,
                   terrain_, graph_, trigger_section_, place_, transform_,
                   click_),
      inspect_(prefs_, [this] { prefs_file_.mark(); }),
      inspect_window_(inspect_),
      preview_(options_, session_, shown_, camera_, view_, prefs_, window_,
               reveal_, capture_, opener_, terrain_, transform_, inspect_,
               inspect_window_),
      play_test_(options_, session_, shown_, camera_, save_slot_, terrain_),
      play_menu_(session_, shown_, selection_, preview_, play_test_, inspect_),
      prefs_sync_(prefs_, prefs_file_, view_, save_slot_, shown_, opener_,
                  window_, transform_, place_, markers_, links_),
      preferences_(window_, prefs_, prefs_file_, view_, shown_, opener_),
      about_(session_, window_, prefs_),
      view_menu_({session_, shown_, selection_, camera_, window_, view_, prefs_,
                  prefs_file_, opener_, layout_, assets_, tables_, effects_,
                  graph_, details_, transform_, markers_, links_}),
      shortcuts_({session_, camera_, window_, viewport_, save_, missions_,
                  help_window_, place_, edits_, play_menu_, terrain_tools_}),
      main_menu_({options_,     session_,       selection_, prefs_,
                  save_slot_,   save_,          save_as_,   prompt_,
                  missions_,    mods_window_,   new_maps_,  preferences_,
                  help_window_, about_,         edits_,     prefs_sync_,
                  transform_,   terrain_tools_, view_menu_, play_menu_,
                  shortcuts_,   autosave_}),
      mcp_play_(session_, shown_, preview_, terrain_),
      mcp_shots_(viewport_),
      mcp_calls_(session_, shown_, opener_, save_slot_),
      mcp_session_(session_, save_slot_, save_, tables_, mcp_calls_, mcp_play_,
                   mcp_shots_),
      mcp_missions_(session_, shown_, camera_, save_slot_, opener_, prompt_,
                    missions_, new_maps_, mcp_calls_),
      mcp_entities_(session_, shown_, assets_, mcp_calls_),
      mcp_entity_edits_(session_, shown_, selection_, opener_, picker_,
                        mcp_calls_),
      mcp_graph_(session_, camera_, graph_, mcp_calls_),
      mcp_tables_(session_, save_slot_, assets_, tables_, mcp_calls_),
      mcp_terrain_(shown_, terrain_, terrain_tools_, mcp_calls_),
      mcp_tools_({mcp_session_, mcp_missions_, mcp_entities_, mcp_entity_edits_,
                  mcp_graph_, mcp_tables_, mcp_terrain_}),
      mcp_(options_, prefs_file_, session_, window_, assets_, commands_,
           mcp_tools_, mcp_play_, mcp_shots_),
      script_(options_, window_, camera_, preview_, assets_, mcp_tools_,
              prompt_) {
    join_parts();
    view_.start(options_, prefs_);
    save_slot_.start(options_, prefs_);
    autosave_.start(Autosave::root_of(options_, prefs_file_.path()));
    prefs_sync_.view_from_prefs();

    // Hidden until its first frame (reveal_): no blank window while the level
    // loads.
    reveal_.step(SplashScreen::renderer);
    if (!window_.open(options_, prefs_)) {
        return;
    }

    window_.start_imgui(options_);
    layout_.start(EditorLayout::layout_file(options_, prefs_file_.path()));
    // The panels run inside the present, the frame's draws recorded: a level
    // change asked there waits for the next frame's start (show_asked()).
    window_.imgui()->build = [this] {
        // Back to Now even when a panel throws: MCP opens must not queue.
        struct ChangesNow {
            MissionOpener& opener;
            ~ChangesNow() { opener.set_changes(LevelChanges::Now); }
        } restore{opener_};

        opener_.set_changes(LevelChanges::NextFrame);
        panels();
    };

    // The first start (no scale kept) takes the system's; an automatic scale
    // follows the window's display.
    const auto follow_scale = [this](float scale) {
        if (prefs_.follow_system_scale(scale)) {
            prefs_file_.mark();
        }
    };
    follow_scale(window_.imgui()->system_scale());
    window_.imgui()->display_scale_changed = follow_scale;

    make_resources();
    const retroeng::render::Renderer& renderer = *window_.renderer();
    retroeng::Log::info(
        "Edit",
        "GPU: " + renderer.gpu().device + " on " +
            retroeng::render::gpu_backends::name(renderer.gpu().backend) +
            "; look " + view_.look_name());

    register_commands();
}

EditorApp::~EditorApp() {
    mcp_.close();
    play_test_.end();
    effects_.release();
    keep_window();
}

void EditorApp::join_parts() {
    shown_.released = [this] {
        terrain_.level_changed();
        terrain_panel_.level_changed();
    };
    opener_.data_released = [this] { effects_.release(); };
    opener_.document_closed = [this] { terrain_.forget_document(); };
    opener_.level_shown = [this] {
        links_.invalidate();
        markers_.invalidate();
    };

    session_.opened = [this] {
        terrain_.forget_document();
        terrain_panel_.level_changed();
        graph_.forget_document();
        opener_.rebuild_at(0);
        transform_.forget();
        click_.link_from.reset();
        autosave_.opened();
    };
    // An edited layer bakes again once its edits paused.
    session_.layer_changed = [this](const std::string& layer) {
        links_.invalidate();
        if (shown_.layer() == layer) {
            opener_.rebuild_at(now_ns() + 250'000'000);
        }
    };
    session_.outliner_changed = [this](const std::string& layer) {
        if (shown_.layer() == layer) {
            opener_.rebuild_at(now_ns());
        }
    };

    // The level bakes again after the C# RebuildDelay (0.3 s).
    tables_.robots_changed = [this] {
        opener_.rebuild_at(last_frame_ns_ + 300'000'000);
    };
    save_.ask_name = [this] { save_as_.ask(); };
    save_.saved = [this] { autosave_.discard(AutosaveEnd::Saved); };
    prompt_.discarded = [this] { autosave_.discard(AutosaveEnd::Discarded); };
}

void EditorApp::make_resources() {
    // Before the level's mark: a re-bake after an edit releases everything made
    // after it.
    outlines_.make();
    place_drag_.make();
    transform_.make();
    markers_.make();
    links_.make();
    viewport_.make_target();
    shown_.mark();
}

void EditorApp::register_commands() {
    terrain_tools_.register_commands(commands_);
    new_maps_.register_commands(commands_);
    entity_commands_.register_commands(commands_);
    about_.register_commands(commands_);
    prefs_sync_.register_commands(commands_);
}

void EditorApp::keep_window() {
    if (!prefs_file_.path()) {
        return;
    }
    prefs_sync_.capture();
    place_keeper_.capture();
    if (!options_.offscreen && window_.tracker()) {
        prefs_.window = window_.tracker()->current();
    }
    prefs_file_.save();
}

}  // namespace skynet::editor
