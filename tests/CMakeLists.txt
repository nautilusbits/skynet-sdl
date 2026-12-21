# doctest: the engine's doctest::doctest (RETROENG_DOCTEST, on with the
# tests). An SDK ships none: the engine's pinned commit is fetched here; the
# pin must stay the engine's RETROENG_DOCTEST_COMMIT.
set(SKYNET_DOCTEST_COMMIT 2d0a9359a60c51affe2a9bebb1be1dca47868151)  # v2.5.3
if(RETROENG_DIR AND NOT SKYNET_RETROENG_SDK)
    file(STRINGS "${RETROENG_DIR}/cmake/RetroEngDependencies.cmake" pin
        REGEX "^set.RETROENG_DOCTEST_COMMIT ")
    if(NOT pin MATCHES "${SKYNET_DOCTEST_COMMIT}")
        message(WARNING "The engine pins another doctest (${pin}) than "
            "SKYNET_DOCTEST_COMMIT in tests/CMakeLists.txt")
    endif()
endif()
if(NOT TARGET doctest::doctest)
    include(FetchContent)
    set(DOCTEST_NO_INSTALL ON CACHE BOOL "" FORCE)
    set(DOCTEST_WITH_TESTS OFF CACHE BOOL "" FORCE)
    set(DOCTEST_WITH_MAIN_IN_STATIC_LIB OFF CACHE BOOL "" FORCE)
    FetchContent_Declare(doctest
        GIT_REPOSITORY https://github.com/doctest/doctest.git
        GIT_TAG ${SKYNET_DOCTEST_COMMIT}
        GIT_PROGRESS TRUE)
    FetchContent_MakeAvailable(doctest)
    if(NOT TARGET doctest::doctest)
        add_library(doctest::doctest ALIAS doctest)
    endif()
endif()

# One file per suite: <area>/<name>_tests.cpp holds TEST_SUITE("<name>").
set(skynet_test_sources
    formats/palette_tests.cpp
    formats/bsa_tests.cpp
    formats/fnt_font_tests.cpp
    formats/img_cfa_tests.cpp
    formats/prs_tests.cpp
    formats/texture_bank_tests.cpp
    formats/map_file_tests.cpp
    formats/wld_tests.cpp
    formats/wld_fit_tests.cpp
    formats/controls_dat_tests.cpp
    formats/net_level_list_tests.cpp
    formats/briefing_tests.cpp
    formats/hmi_file_tests.cpp
    formats/model3d_tests.cpp
    formats/ais_data_tests.cpp
    formats/map_writer_tests.cpp
    formats/game_data_locator_tests.cpp
    world/level_tests.cpp
    world/baking_tests.cpp
    world/water_tests.cpp
    world/collision_tests.cpp
    world/player_start_tests.cpp
    gameplay/player_tests.cpp
    gameplay/weapons_tests.cpp
    gameplay/enemies_tests.cpp
    gameplay/robots_tests.cpp
    render/weapon_renderer_tests.cpp
    render/indoor_shading_tests.cpp
    world/behaviour_tests.cpp
    data/table_schemas_tests.cpp
    data/game_tables_tests.cpp
    audio/audio_tests.cpp
    ui/hud_tests.cpp
    gameplay/vehicles_tests.cpp
    assets/mods_tests.cpp
    assets/mod_cache_tests.cpp
    assets/lod_tests.cpp
    world/navigation_tests.cpp
    render/interpolation_tests.cpp
    render/enhanced_tests.cpp
    render/sky_tests.cpp
    render/automap_tests.cpp
    ui/devtools_tests.cpp
    ui/menu_tests.cpp
    gameplay/full_pickups_tests.cpp
    audio/sound_font_tests.cpp
    audio/meltysynth_tests.cpp
    net/campaign_scanner_tests.cpp
    net/net_tests.cpp
    gameplay/campaign_tests.cpp
    gameplay/demos_tests.cpp
    app/app_tests.cpp
    app/menu_keyboard_tests.cpp
    app/camera_path_tests.cpp
    app/present_rate_tests.cpp
    assets/upscale_tests.cpp
    # G3: jeep and deathmatch play
    gameplay/jeep_tests.cpp
    net/dm_play_tests.cpp
    gameplay/weapons_dos_tests.cpp
    # G1: infra
    settings/storage_tests.cpp
    gameplay/progress_tests.cpp
    assets/mods_infra_tests.cpp
    # G4: world
    gameplay/player_ledge_tests.cpp
    world/world_bake_tests.cpp
    # G2: robots
    gameplay/robot_parts_tests.cpp
    gameplay/robot_ai_tests.cpp
    # The HKs: the bomber's bombs (#97), the turn and the rear gun (#98)
    gameplay/hk_tests.cpp
    gameplay/robot_combat_tests.cpp
    gameplay/robot_witness_tests.cpp
    gameplay/robot_slope_tests.cpp
    gameplay/robot_contact_tests.cpp
    # Robots a switch lets in (#113)
    gameplay/robot_spawn_tests.cpp
    gameplay/stair_headroom_tests.cpp
    # G5: campaign integration
    gameplay/session_dos_tests.cpp
    # G8a: menus, HUD, movies
    formats/vid_file_tests.cpp
    app/movie_tests.cpp
    ui/menu_g8_tests.cpp
    # G8b: touch, renderer options
    ui/touch_tests.cpp
    render/enhanced_g8_tests.cpp
    # G6a: lamps from the art, 3D VIEW HUD rows, near plane
    render/lamps_g6_tests.cpp
    # G6b: grade, haze, bounce, lamp shadows, static casters, muzzle flashes
    render/look_g6_tests.cpp
    render/lamp_shadows_tests.cpp
    render/seam_weld_tests.cpp
    # G6 B: baked light, reflection probes
    render/irradiance_files_tests.cpp
    render/irradiance_job_tests.cpp
    render/irradiance_scene_tests.cpp
    render/reflection_tests.cpp
    # 1.6 parity gaps: step out, rebind restore, board scale
    app/parity_gaps_tests.cpp
    # The editor's start-up splash (SplashTests.cs)
    editor/edit_splash_tests.cpp
    # The docked panels' X (EditorWindowsTests.cs)
    editor/edit_panels_tests.cpp
    # Unsaved robot models as the save mod's overlay
    editor/robot_overlay_tests.cpp
    # Heightmap PNGs (TerrainPng)
    editor/terrain_png_tests.cpp
    # Opens asked from the panels wait for the next frame
    editor/mission_opener_tests.cpp
    # The view gizmo's axes and the FLAT look's shading
    editor/view_look_tests.cpp
    # The panels' units: degrees, world height, no-op drags
    editor/panel_units_tests.cpp
    # The Place panel's descriptions and notes
    editor/place_info_tests.cpp
    # Box select: the rectangle's hits and the selection they make
    editor/box_select_tests.cpp
    # Autosave: names, rotation, atomic copies, the newer copy offered
    editor/autosave_store_tests.cpp
    # TerrainEdit: its change check, an autosave's terrain restored
    editor/terrain_edit_tests.cpp
    # Play > Preview reads the game's settings, never writes them
    editor/preview_settings_tests.cpp
    # Preview's Inspect overlay: labels, toggles, command, projection
    editor/inspect_tests.cpp
    # Play > Fire trigger set off in the running preview
    editor/trigger_fire_tests.cpp
    # The Assets panel's thumbnail size, cache and model thumbnails
    editor/asset_thumbs_tests.cpp
    # The bots' nodes, aim, traits and seed (BotNodeTests.cs)
    net/bot_node_tests.cpp
    # Bots on Highway City's overpass (BotRideTests.cs, BotRideArenaTests)
    net/bot_ride_arena_tests.cpp
    # The demo's chase camera: glide, kept out of walls
    net/chase_camera_tests.cpp
    # The soldier at parked DM vehicles (ParkedBlockTests.cs)
    net/parked_block_tests.cpp
    # Bots' path searches within their budget (BotNavTests.cs)
    net/bot_nav_tests.cpp
    # What a robot sees of him (the gun tower in the canyon of mission 1)
    gameplay/turret_sight_tests.cpp
    # Walkers on the floor under them (#87)
    gameplay/walker_floor_tests.cpp
    # Robots nobody can see indoors are not drawn (cell PVS)
    gameplay/robot_cull_tests.cpp
    # The master server and the game with it (DmMasterTests.cs,
    # ConfigSampleTests.cs)
    net/dm_master_tests.cpp
    # Another build's cache is deleted (#112)
    app/cache_version_tests.cpp
    # Android's storage setup (StorageTests.cs)
    app/setup_storage_tests.cpp
    app/data_setup_tests.cpp
    # The desktop's data folder lookup
    app/data_root_tests.cpp
)
add_executable(skynet_tests support/main.cpp support/test_support.cpp
               ${skynet_test_sources})
target_link_libraries(skynet_tests PRIVATE doctest::doctest skynet_app
                      skynet_formats skynet_data skynet_game skynet_edit_core
                      retroeng_audio
                      skynet_master_core
                      imgui
                      Threads::Threads
                      skynet_warnings)
target_include_directories(skynet_tests PRIVATE .)
# G5: fixtures (tests/saves) by absolute path.
target_compile_definitions(skynet_tests PRIVATE
                           SKYNET_TEST_SOURCE="${CMAKE_CURRENT_SOURCE_DIR}"
                           # The asserts expand to plain calls: quicker to
                           # compile (as the engine's tests).
                           DOCTEST_CONFIG_SUPER_FAST_ASSERTS)

# CTest runs each suite on its own (skynet_tests.<name>): a failure shows by
# name. skynet_tests alone runs them all.
foreach(source IN LISTS skynet_test_sources)
    get_filename_component(suite "${source}" NAME_WE)
    string(REGEX REPLACE "_tests$" "" suite "${suite}")
    add_test(NAME skynet_tests.${suite}
             COMMAND skynet_tests --test-suite=${suite})
endforeach()

# The `test` build preset's target: the game's tests, the exes no_data_*
# start and, from a source checkout, the engine's tests (an SDK has none).
add_custom_target(skynet_all_tests)
add_dependencies(skynet_all_tests skynet_tests)
foreach(target skynet skynet_edit retroeng_tests)
    if(TARGET ${target})
        add_dependencies(skynet_all_tests ${target})
    endif()
endforeach()
# Modules include only the ones below them.
add_test(NAME layers COMMAND ${CMAKE_COMMAND}
    -DSRC=${PROJECT_SOURCE_DIR}/src -P ${CMAKE_CURRENT_SOURCE_DIR}/layers.cmake)

# No game data in a run nobody can answer: a prompt non-zero exit.
set(no_data ${CMAKE_CURRENT_BINARY_DIR}/no_data)
if(TARGET skynet)
    add_test(NAME no_data_game COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:skynet> -DDIR=${no_data}/game
        -DLOGS=${no_data}/game/logs -DARGS=--offscreen,--no-sound
        -P ${CMAKE_CURRENT_SOURCE_DIR}/no_data.cmake)
endif()
if(TARGET skynet_edit)
    add_test(NAME no_data_editor COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:skynet_edit> -DDIR=${no_data}/editor
        -DARGS=--offscreen
        -P ${CMAKE_CURRENT_SOURCE_DIR}/no_data.cmake)
    # Every panel and window drawn: no two widgets of a window share an ID.
    add_test(NAME editor_ids COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:skynet_edit>
        -DDIR=${CMAKE_CURRENT_BINARY_DIR}/editor_ids
        -P ${CMAKE_CURRENT_SOURCE_DIR}/editor_ids.cmake)
    set_tests_properties(editor_ids PROPERTIES
        SKIP_REGULAR_EXPRESSION "skipped: no SKYNET_TEST_DATA")
    # Play > Preview: the mouse looks, the game's console takes the keys.
    add_test(NAME editor_preview COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:skynet_edit>
        -DDIR=${CMAKE_CURRENT_BINARY_DIR}/editor_preview
        -P ${CMAKE_CURRENT_SOURCE_DIR}/editor_preview.cmake)
    set_tests_properties(editor_preview PROPERTIES
        SKIP_REGULAR_EXPRESSION "skipped: no SKYNET_TEST_DATA")
endif()

# A deliberate sanitizer trip (san-tests.sh trip): not a test, it must fail.
add_executable(san_trip support/san_trip.cpp)
target_link_libraries(san_trip PRIVATE Threads::Threads)
