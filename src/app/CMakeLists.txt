# The host's own parts, apart from the executable so the tests can reach them:
# the command line, the modes and the loop.
add_library(skynet_app STATIC
    android_setup.cpp
    app_format.cpp
    app_host.cpp
    app_host_build.cpp
    app_host_capture.cpp
    app_host_commands.cpp
    app_host_game.cpp
    app_host_level.cpp
    app_host_menus.cpp
    app_host_settings.cpp
    app_host_start.cpp
    app_host_threads.cpp
    app_host_view_commands.cpp
    app_modes.cpp
    app_paths.cpp
    app_tools.cpp
    app_zones.cpp
    automap_overlay.cpp
    avatar_drawer.cpp
    block_opening.cpp
    campaign_demos.cpp
    data_check.cpp
    data_setup.cpp
    dev_overlay.cpp
    display_state.cpp
    editor_playtest.cpp
    engine_sound.cpp
    camera_path.cpp
    frame_camera.cpp
    game_context.cpp
    hires_job.cpp
    hit_flash_view.cpp
    irradiance_loader.cpp
    loading_screen.cpp
    menu_keyboard.cpp
    menu_script.cpp
    mod_mounts.cpp
    mod_sync.cpp
    movie_player.cpp
    net_play.cpp
    options.cpp
    present_mode.cpp
    present_pacer.cpp
    present_rate.cpp
    platform_hooks.cpp
    reflection_loader.cpp
    resource_churn.cpp
    scope_inset.cpp
    sound_font_choice.cpp
    start_splash.cpp
    stereo_view.cpp
    storage_migration.cpp
    touch_places.cpp
)
target_include_directories(skynet_app PUBLIC "${SKYNET_SOURCE_ROOT}")
target_link_libraries(skynet_app PUBLIC skynet_game retroeng_render
                      retroeng_audio retroeng_platform PRIVATE skynet_warnings)
set_source_files_properties(start_splash.cpp PROPERTIES
    COMPILE_DEFINITIONS "SKYNET_BUILD_DATE=\"${SKYNET_BUILD_DATE}\"")

# The playable build: a window, the campaign session, the level and the DOS HUD.
if(ANDROID)
    # SDL's activity loads libSDL3.so and libmain.so and calls SDL_main, so the
    # same main() becomes the app's native library (as the engine's sandbox).
    add_library(main SHARED main.cpp)
    # The log's [Start] line (no commit here: the app has its own version).
    target_compile_definitions(main PRIVATE
        SKYNET_FULL_VERSION="${PROJECT_VERSION}")
    target_link_libraries(main PRIVATE
        skynet_app skynet_game retroeng_render retroeng_audio retroeng_platform
        SDL3::SDL3 skynet_warnings)
else()
    add_executable(skynet main.cpp)
    # The exe is skynet-sdl (as the C# port's is): the game lives in a SkyNET
    # folder that holds the original DOS SKYNET.EXE, and a build here must not
    # overwrite it.
    set_target_properties(skynet PROPERTIES OUTPUT_NAME "skynet-sdl")
    skynet_gui_exe(skynet)
    skynet_exe_resources(skynet skynet-sdl skynet.ico)
    # The log's [Start] line: the version and the commit, as C#'s
    # InformationalVersion ("1.6.2+<sha>"); only main.cpp gets it, so a new
    # commit does not rebuild the game.
    find_package(Git QUIET)
    set(SKYNET_COMMIT "")
    if(GIT_FOUND)
        execute_process(COMMAND "${GIT_EXECUTABLE}" rev-parse HEAD
            WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}"
            OUTPUT_VARIABLE SKYNET_COMMIT OUTPUT_STRIP_TRAILING_WHITESPACE
            ERROR_QUIET)
        # A new commit configures again, so the line names the built one.
        execute_process(COMMAND "${GIT_EXECUTABLE}" rev-parse --git-path HEAD
            WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}"
            OUTPUT_VARIABLE SKYNET_GIT_HEAD OUTPUT_STRIP_TRAILING_WHITESPACE
            ERROR_QUIET)
        execute_process(COMMAND "${GIT_EXECUTABLE}" symbolic-ref -q HEAD
            WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}"
            OUTPUT_VARIABLE SKYNET_GIT_REF OUTPUT_STRIP_TRAILING_WHITESPACE
            ERROR_QUIET)
        set(SKYNET_GIT_WATCH "${SKYNET_GIT_HEAD}")
        if(SKYNET_GIT_REF)
            execute_process(COMMAND "${GIT_EXECUTABLE}" rev-parse
                    --git-path "${SKYNET_GIT_REF}"
                WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}"
                OUTPUT_VARIABLE SKYNET_GIT_REF_FILE
                OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
            list(APPEND SKYNET_GIT_WATCH "${SKYNET_GIT_REF_FILE}")
        endif()
        foreach(watched IN LISTS SKYNET_GIT_WATCH)
            get_filename_component(watched "${watched}" ABSOLUTE
                BASE_DIR "${PROJECT_SOURCE_DIR}")
            if(EXISTS "${watched}")
                set_property(DIRECTORY APPEND PROPERTY
                    CMAKE_CONFIGURE_DEPENDS "${watched}")
            endif()
        endforeach()
    endif()
    set(SKYNET_FULL_VERSION "${PROJECT_VERSION}")
    if(SKYNET_COMMIT)
        set(SKYNET_FULL_VERSION "${PROJECT_VERSION}+${SKYNET_COMMIT}")
    endif()
    target_compile_definitions(skynet PRIVATE
        SKYNET_FULL_VERSION="${SKYNET_FULL_VERSION}")
    target_link_libraries(skynet PRIVATE
        skynet_app skynet_game retroeng_render retroeng_audio retroeng_platform
        SDL3::SDL3 skynet_warnings)
endif()
