# The game's sources, a folder and a library per module; headers stand beside
# their sources and are included from here ("gameplay/weapons/weapon_system.h").
# A module uses only the ones before it (tests/layers.cmake checks it):
#
#   app, editor
#   master      the master server (the engine alone, no module here)
#   ui         the HUD, the menus, the automap
#   render      the level, actors, weapons and effects drawn
#   settings    what the player chose
#   net         deathmatch
#   gameplay    the soldier, weapons, robots, vehicles, the campaign
#   world       a map: ground, collision, navigation, scripts, lights, baking
#   assets      textures, models, mods, missions
#   audio       sound and music
#   storage     the game's folders
#   data        the DOS program's tables
#   formats     the DOS files
#   core        what every module uses
set(SKYNET_SOURCE_ROOT "${CMAKE_CURRENT_SOURCE_DIR}")
# The exes and a shared SDL3 together, at the build folder's root.
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}")

foreach(module core formats data storage audio assets world gameplay net
        settings render ui)
    add_subdirectory(${module})
endforeach()

# The whole game without its window and loop (the app's).
add_library(skynet_game INTERFACE)
target_link_libraries(skynet_game INTERFACE skynet_ui)
target_compile_definitions(skynet_game INTERFACE
    SKYNET_VERSION="${PROJECT_VERSION}")

include("${PROJECT_SOURCE_DIR}/cmake/commit.cmake")

# The editor is a desktop app; the Android packaging ships the game alone.
if(NOT ANDROID)
    add_subdirectory(editor)
    # The master server: the engine's net library only, no game module.
    add_subdirectory(master)
endif()
add_subdirectory(app)
