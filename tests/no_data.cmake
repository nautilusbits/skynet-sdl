# A run with no game data, where nobody can answer a dialog: it must exit
# non-zero at once, not wait on a hidden message box.
# cmake -DEXE=<exe> -DDIR=<scratch folder> [-DARGS=a,b] [-DLOGS=<dir>]
#       -P no_data.cmake
# ARGS: comma-separated (add_test splits on ';'). LOGS: the run's --log-dir,
# searched for the line; a GUI exe's console output is often lost.

set(timeout_seconds 30)
set(expected "No game data found")

file(REMOVE_RECURSE "${DIR}")
file(MAKE_DIRECTORY "${DIR}/data")
string(REPLACE "," ";" args "${ARGS}")
if(LOGS)
    list(APPEND args --log-dir "${LOGS}")
endif()

execute_process(
    COMMAND "${EXE}" --data "${DIR}/data" ${args}
    WORKING_DIRECTORY "${DIR}"
    TIMEOUT ${timeout_seconds}
    RESULT_VARIABLE result)

if(NOT result MATCHES "^-?[0-9]+$")
    message(FATAL_ERROR "no exit within ${timeout_seconds} s: ${result}")
endif()
if(result EQUAL 0)
    message(FATAL_ERROR "exit code 0 without data")
endif()
if(NOT LOGS)
    return()
endif()

# The log must say why.
set(text "")
file(GLOB logs "${LOGS}/*")
foreach(log IN LISTS logs)
    file(READ "${log}" body)
    string(APPEND text "${body}")
endforeach()
if(NOT text MATCHES "${expected}")
    message(FATAL_ERROR "no '${expected}' line in ${LOGS}:\n${text}")
endif()
