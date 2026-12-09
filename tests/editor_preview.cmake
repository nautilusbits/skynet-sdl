# Play > Preview takes the mouse and the console as the game does: a mouse
# moved turns the soldier, the console key opens the game's console, a line
# typed there runs (god), nextlevel is refused, map plays the edited map,
# Esc closes it, a second Esc ends the preview.
# Input goes as SDL events through ImGui's tap, as a user's does.
# Needs the game's data (SKYNET_TEST_DATA); without it the test is skipped.
# cmake -DEXE=<skynetedit> -DDIR=<scratch folder> -P editor_preview.cmake

set(timeout_seconds 300)

if(NOT DEFINED ENV{SKYNET_TEST_DATA} OR "$ENV{SKYNET_TEST_DATA}" STREQUAL "")
    message("skipped: no SKYNET_TEST_DATA")
    return()
endif()

# Offscreen frames are short: a wait of 400 spans a few game ticks.
set(steps
    "wait 20" preview "wait 400" report "look 400 0" "wait 400" report
    "press grave" "wait 3" "look 400 0" "text god" "press Return" "wait 400"
    report "text nextlevel" "press Return" "wait 5" report "text map 210"
    "press Return" "wait 5" report
    "press Escape" "wait 3" report "press Escape" "wait 3" report quit)
list(JOIN steps ";" script)

# Its own preferences and mods: nothing of the user's is read or written.
file(REMOVE_RECURSE "${DIR}")
file(MAKE_DIRECTORY "${DIR}/mods")
execute_process(
    COMMAND "${EXE}" --offscreen --console-log --mission 1 --frames 5000
            --data "$ENV{SKYNET_TEST_DATA}" --prefs "${DIR}/prefs.json"
            --mods-dir "${DIR}/mods" --script "${script}"
    WORKING_DIRECTORY "${DIR}"
    TIMEOUT ${timeout_seconds}
    RESULT_VARIABLE result
    OUTPUT_VARIABLE output
    ERROR_VARIABLE output)

string(REGEX MATCHALL "report: [^\n]*" reports "${output}")
list(JOIN reports "\n" shown)
list(LENGTH reports count)
if(NOT count EQUAL 7)
    message(FATAL_ERROR "exit ${result}, 7 reports wanted:\n${shown}")
endif()
list(GET reports 0 start)
list(GET reports 1 turned)
list(GET reports 2 typed)
list(GET reports 3 refused)
list(GET reports 4 mapped)
list(GET reports 5 closed)
list(GET reports 6 ended)

# The mouse turns the soldier.
string(REGEX MATCH "yaw [-0-9.]+" start_yaw "${start}")
string(REGEX MATCH "yaw [-0-9.]+" turned_yaw "${turned}")
if(start_yaw STREQUAL turned_yaw)
    message(FATAL_ERROR "the mouse did not turn the soldier:\n${shown}")
endif()

# The console opens on its key, takes the line and holds the mouse look.
string(REGEX MATCH "yaw [-0-9.]+" typed_yaw "${typed}")
if(NOT typed MATCHES "console open" OR NOT typed MATCHES "god on" OR
   NOT typed_yaw STREQUAL turned_yaw)
    message(FATAL_ERROR "the console did not take the keys:\n${shown}")
endif()

# A mission change would play the open mission's file under another
# number: refused. A map of the open mission plays as edited.
if(NOT refused MATCHES "Not in preview" OR NOT mapped MATCHES "as edited")
    message(FATAL_ERROR "map / nextlevel not as the preview wants:\n${shown}")
endif()

# Esc closes the console, the preview still runs; a second Esc ends it.
if(NOT closed MATCHES "console closed" OR NOT ended MATCHES "no preview")
    message(FATAL_ERROR "Esc did not close the console, then the "
                        "preview:\n${shown}")
endif()
