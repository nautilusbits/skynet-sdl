# skynet-master: the master server, a console program around the engine's
# MasterServer (docs/multiplayer.md "Master server"). It uses the engine's net
# library alone, none of the game's modules: no SDL, window, sound or data.
add_library(skynet_master_core STATIC
    master_console.cpp
    master_options.cpp
    master_runner.cpp
    master_settings.cpp
    stdin_lines.cpp
)
target_include_directories(skynet_master_core PUBLIC "${SKYNET_SOURCE_ROOT}")
target_link_libraries(skynet_master_core PUBLIC retroeng_net
                      PRIVATE skynet_warnings)

# A console program (not skynet_gui_exe): Ctrl+C and stdin reach it.
add_executable(skynet_master main.cpp)
set_target_properties(skynet_master PROPERTIES OUTPUT_NAME "skynet-master")
skynet_exe_resources(skynet_master skynet-master skynet.ico)
target_compile_definitions(skynet_master PRIVATE
    SKYNET_VERSION="${PROJECT_VERSION}")
target_link_libraries(skynet_master PRIVATE skynet_master_core skynet_warnings)
