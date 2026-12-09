# The editor's panels and windows without ImGui ID conflicts (--check-ids):
# mission 1 shown, an entity of each kind selected, each Terrain tool.
# Needs the game's data (SKYNET_TEST_DATA); without it the test is skipped.
# cmake -DEXE=<skynetedit> -DDIR=<scratch folder> -P editor_ids.cmake

set(timeout_seconds 300)

if(NOT DEFINED ENV{SKYNET_TEST_DATA} OR "$ENV{SKYNET_TEST_DATA}" STREQUAL "")
    message("skipped: no SKYNET_TEST_DATA")
    return()
endif()

# Its own preferences and mods: nothing of the user's is read or written.
file(REMOVE_RECURSE "${DIR}")
file(MAKE_DIRECTORY "${DIR}/mods")
execute_process(
    COMMAND "${EXE}" --check-ids --offscreen --console-log --mission 1
            --data "$ENV{SKYNET_TEST_DATA}" --prefs "${DIR}/prefs.json"
            --mods-dir "${DIR}/mods"
    WORKING_DIRECTORY "${DIR}"
    TIMEOUT ${timeout_seconds}
    RESULT_VARIABLE result
    OUTPUT_VARIABLE output
    ERROR_VARIABLE output)

if(NOT result EQUAL 0)
    string(REGEX MATCHALL "[^\n]*(ImGui ID|error)[^\n]*" lines "${output}")
    list(JOIN lines "\n" lines)
    message(FATAL_ERROR "--check-ids exit ${result}:\n${lines}")
endif()
