# The mission editor (SkyNetEdit): the edited layers over their DOS maps, the
# trigger graph, its checks and its edits, the panels and the MCP tools.
add_library(skynet_edit_core STATIC
    about_box.cpp
    about_window.cpp
    autosave.cpp
    autosave_store.cpp
    box_select.cpp
    act_catalog.cpp
    capture_clock.cpp
    detail_widgets.cpp
    details_model.cpp
    details_panel.cpp
    edit_document.cpp
    editor_app.cpp
    editor_app_draw.cpp
    editor_app_ids.cpp
    editor_app_panels.cpp
    editor_app_run.cpp
    editor_arena.cpp
    editor_asset_host.cpp
    editor_assets.cpp
    editor_audio.cpp
    editor_camera.cpp
    editor_clock.cpp
    editor_effects.cpp
    editor_keys.cpp
    editor_layout.cpp
    editor_options.cpp
    editor_panels.cpp
    editor_prefs.cpp
    editor_robots.cpp
    editor_script.cpp
    editor_session.cpp
    editor_tables.cpp
    editor_versions.cpp
    editor_viewers.cpp
    editor_window.cpp
    editor_world.cpp
    effect_stage.cpp
    effects_window.cpp
    entity_arrange.cpp
    entity_clipboard.cpp
    entity_commands.cpp
    entity_details.cpp
    entity_drag.cpp
    entity_model.cpp
    entity_picking.cpp
    flat_level.cpp
    flat_shade.cpp
    game_assets.cpp
    game_assets_preview.cpp
    game_process.cpp
    glb_writer.cpp
    gltf_export.cpp
    gltf_pack.cpp
    graph_camera.cpp
    graph_canvas.cpp
    graph_edits.cpp
    graph_layout.cpp
    graph_layouts.cpp
    help_texts.cpp
    help_tips.cpp
    help_window.cpp
    id_check.cpp
    inspect_labels.cpp
    inspect_model.cpp
    inspect_window.cpp
    level_terrain.cpp
    link_lines.cpp
    live_ground.cpp
    log_panel.cpp
    main_menu.cpp
    marker_boxes.cpp
    material_edits.cpp
    mcp_args.cpp
    mcp_calls.cpp
    mcp_entity_edits.cpp
    mcp_entity_json.cpp
    mcp_entity_tools.cpp
    mcp_graph_tools.cpp
    mcp_mission_tools.cpp
    mcp_play_test.cpp
    mcp_registrar.cpp
    mcp_service.cpp
    mcp_session_tools.cpp
    mcp_shots.cpp
    mcp_table_tools.cpp
    mcp_terrain_tools.cpp
    mcp_text.cpp
    mcp_tools.cpp
    mission_browser.cpp
    mission_edits.cpp
    mission_form.cpp
    mission_opener.cpp
    mission_panel.cpp
    mission_save.cpp
    mod_mounts.cpp
    model_replace.cpp
    model_section.cpp
    model_subject.cpp
    model_viewer.cpp
    model_viewer_host.cpp
    model_viewer_view.cpp
    mods_window.cpp
    music_viewer.cpp
    new_map.cpp
    new_map_windows.cpp
    new_mission.cpp
    outliner_filter.cpp
    outliner_panel.cpp
    outliner_states.cpp
    panel_units.cpp
    panel_widgets.cpp
    place_drag.cpp
    place_info.cpp
    place_keeper.cpp
    place_list.cpp
    place_palette.cpp
    place_panel.cpp
    play_key.cpp
    play_menu.cpp
    play_test.cpp
    play_test_runner.cpp
    preferences_window.cpp
    prefs_file.cpp
    prefs_sync.cpp
    preview_console.cpp
    preview_player.cpp
    preview_settings.cpp
    preview_session.cpp
    robot_assets.cpp
    robot_model_edits.cpp
    robot_table_source.cpp
    robot_tables.cpp
    robot_type_edits.cpp
    robot_type_section.cpp
    save_as_window.cpp
    save_slot.cpp
    save_target.cpp
    script_runner.cpp
    selection.cpp
    selection_edits.cpp
    selection_outlines.cpp
    shortcuts.cpp
    shown_level.cpp
    sound_edits.cpp
    sound_usage.cpp
    sound_viewer.cpp
    sound_viewer_host.cpp
    splash_screen.cpp
    sprite_model_table.cpp
    sprite_viewer.cpp
    sprite_viewer_host.cpp
    status_bar.cpp
    table_grid.cpp
    table_hints.cpp
    table_order.cpp
    table_sources.cpp
    tables_window.cpp
    terrain_brush.cpp
    terrain_edit.cpp
    terrain_generator.cpp
    terrain_import.cpp
    terrain_mode.cpp
    terrain_mode_brush.cpp
    terrain_mode_model.cpp
    terrain_mode_view.cpp
    terrain_noise.cpp
    terrain_panel.cpp
    terrain_png.cpp
    terrain_tools.cpp
    title_art.cpp
    transform_tool.cpp
    trigger_chains.cpp
    trigger_driver.cpp
    trigger_fields.cpp
    trigger_graph.cpp
    trigger_graph_checks.cpp
    trigger_graph_panel.cpp
    trigger_graph_verify.cpp
    trigger_graph_view.cpp
    trigger_graph_window.cpp
    trigger_graph_window_side.cpp
    trigger_section.cpp
    trigger_text.cpp
    unsaved_prompt.cpp
    unsaved_robots.cpp
    validation.cpp
    validation_list.cpp
    validation_panel.cpp
    view_choices.cpp
    view_clicks.cpp
    view_gizmo.cpp
    view_menu.cpp
    view_picker.cpp
    view_shot.cpp
    viewer_studio.cpp
    viewer_target.cpp
    viewport.cpp
    window_reveal.cpp
)
target_include_directories(skynet_edit_core PUBLIC "${SKYNET_SOURCE_ROOT}")
target_link_libraries(skynet_edit_core
    PUBLIC skynet_game retroeng_editor
    PRIVATE imgui skynet_warnings)
# Dear ImGui's item hooks for --check-ids (editor/imgui_item_hooks.h): off
# in an SDK's prebuilt ImGui. Unused hooks cost one test per item.
if(TARGET imgui AND NOT SKYNET_RETROENG_SDK)
    target_compile_definitions(imgui PRIVATE IMGUI_ENABLE_TEST_ENGINE)
    target_sources(imgui PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/imgui_item_hooks.cpp")
    target_include_directories(imgui PRIVATE "${SKYNET_SOURCE_ROOT}")
    target_compile_definitions(skynet_edit_core PRIVATE SKYNET_IMGUI_ITEM_HOOKS)
endif()
set_source_files_properties(editor_versions.cpp PROPERTIES
    COMPILE_DEFINITIONS "SKYNET_BUILD_DATE=\"${SKYNET_BUILD_DATE}\"")

# The editor: a window of its own (ImGui), the mission's world and the panels.
add_executable(skynet_edit main.cpp)
# skynetedit.exe (not skynet_edit.exe): the editor's name in the release beside
# skynet-sdl.exe, as the C# port's SkyNet.Edit builds it.
set_target_properties(skynet_edit PROPERTIES OUTPUT_NAME skynetedit)
skynet_gui_exe(skynet_edit)
# The cache's build, the same as the game's (cmake/commit.cmake).
target_compile_definitions(skynet_edit PRIVATE
    SKYNET_FULL_VERSION="${SKYNET_FULL_VERSION}")
skynet_exe_resources(skynet_edit SkyNetEdit skynetedit.ico)
target_link_libraries(skynet_edit PRIVATE
    skynet_edit_core skynet_game retroeng_editor retroeng_render
    retroeng_platform imgui SDL3::SDL3 skynet_warnings)

# The Place panel's descriptions (PlaceInfo) beside the exe, as `build dist`
# installs them (cmake/package.cmake): copied again whenever they change.
set(skynet_prop_info "${PROJECT_SOURCE_DIR}/assets/editor/prop_info.json")
add_custom_command(OUTPUT "${PROJECT_BINARY_DIR}/prop_info.json"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${skynet_prop_info}"
        "${PROJECT_BINARY_DIR}/prop_info.json"
    DEPENDS "${skynet_prop_info}")
add_custom_target(skynet_edit_data DEPENDS "${PROJECT_BINARY_DIR}/prop_info.json")
add_dependencies(skynet_edit skynet_edit_data)
